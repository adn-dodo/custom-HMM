#define _DEFAULT_SOURCE

#include "hmmInternal.h"

#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>

static bool hasValidBlockLayout(uintptr_t address, uintptr_t end)
{
    if (address >= end || address % ALIGNMENT != 0 ||
        end - address < HEADER_SIZE + MIN_PAYLOAD_SIZE) {
        return false;
    }

    const block *current = (const block *)address;

    if (current->sizeAndFlags & (BLOCK_FLAG_MASK & ~BLOCK_FREE_FLAG)) {
        return false;
    }

    size_t size = getBlockSize(current);

    return size >= MIN_PAYLOAD_SIZE && size <= end - address - HEADER_SIZE;
}

block *findPhysicalBlockByPayload(const void *payload)
{
    if (payload == NULL || heapState.initialProgramBreak == NULL ||
        heapState.programBreak == NULL) {
        return NULL;
    }

    uintptr_t target = (uintptr_t)payload;
    uintptr_t start = (uintptr_t)heapState.initialProgramBreak;
    uintptr_t end = (uintptr_t)heapState.programBreak;

    if (start >= end || end % ALIGNMENT != 0 || target % ALIGNMENT != 0) {
        return NULL;
    }

    void *actualBreak = sbrk(0);

    if (actualBreak == (void *)-1 || (uintptr_t)actualBreak < end) {
        return NULL;
    }

    size_t padding = (ALIGNMENT - start % ALIGNMENT) % ALIGNMENT;

    if (padding >= end - start) {
        return NULL;
    }

    start += padding;

    if (target < start || target >= end) {
        return NULL;
    }

    uintptr_t address = start;
    block *previous = NULL;

    while (address < end) {
        if (!hasValidBlockLayout(address, end)) {
            return NULL;
        }

        block *current = (block *)address;

        if (current->previousPhysical != previous) {
            return NULL;
        }

        uintptr_t payloadAddress = address + HEADER_SIZE;
        uintptr_t nextAddress = payloadAddress + getBlockSize(current);

        if (target == payloadAddress) {
            if (nextAddress == end) {
                if (current != heapState.lastPhysicalBlock) {
                    return NULL;
                }
            } else {
                if (current == heapState.lastPhysicalBlock ||
                    !hasValidBlockLayout(nextAddress, end)) {
                    return NULL;
                }

                block *next = (block *)nextAddress;

                if (next->previousPhysical != current) {
                    return NULL;
                }
            }

            return current;
        }

        if (target < nextAddress) {
            return NULL;
        }

        previous = current;
        address = nextAddress;
    }

    return NULL;
}

_Noreturn void reportHeapError(const char *message, size_t length)
{
    ssize_t written = write(STDERR_FILENO, message, length);
    (void)written;

    abort();
}

block *requireAllocatedBlock(const void *payload)
{
    block *current = findIndexedBlockByPayload(payload);

    if (current == NULL) {
        static const char message[] = "HMM: invalid pointer or corrupted heap\n";

        reportHeapError(message, sizeof(message) - 1);
    }

    if (isBlockFree(current)) {
        static const char message[] = "HMM: operation on a freed block\n";

        reportHeapError(message, sizeof(message) - 1);
    }

    return current;
}

bool validateHeap(void)
{
    uintptr_t start = (uintptr_t)heapState.initialProgramBreak;
    uintptr_t end = (uintptr_t)heapState.programBreak;

    /* Validate the empty heap state. */
    if (start == 0 || end == 0) {
        return start == 0 && end == 0 && heapState.lastPhysicalBlock == NULL &&
               heapState.freeListHead == NULL && getBlockIndexCapacity() == 0 &&
               getBlockIndexCount() == 0;
    }

    if (start >= end || end % ALIGNMENT != 0) {
        return false;
    }

    void *actualBreak = sbrk(0);

    if (actualBreak == (void *)-1 || (uintptr_t)actualBreak < end) {
        return false;
    }

    size_t padding = (ALIGNMENT - start % ALIGNMENT) % ALIGNMENT;

    if (padding >= end - start) {
        return false;
    }

    uintptr_t address = start + padding;

    block *previous = NULL;
    bool previousWasFree = false;
    size_t physicalFreeCount = 0;
    size_t physicalBlockCount = 0;

    /* Validate the entire physical block chain. */
    while (address < end) {
        if (end - address < HEADER_SIZE + MIN_PAYLOAD_SIZE) {
            return false;
        }

        block *current = (block *)address;
        size_t size = getBlockSize(current);

        if (size < MIN_PAYLOAD_SIZE || size > end - address - HEADER_SIZE) {
            return false;
        }

        if (current->sizeAndFlags & (BLOCK_FLAG_MASK & ~BLOCK_FREE_FLAG)) {
            return false;
        }

        if (current->previousPhysical != previous) {
            return false;
        }

        size_t offset;

        if (!getBlockOffset(current, &offset) || !isRegisteredBlockOffset(offset)) {
            return false;
        }

        bool indexedAllocated;

        if (!getBlockIndexAllocationState(offset, &indexedAllocated) ||
            indexedAllocated != !isBlockFree(current)) {
            return false;
        }

        physicalBlockCount++;

        bool currentIsFree = isBlockFree(current);

        if (!currentIsFree && !hasValidAllocationGuard(current)) {
            return false;
        }

        if (currentIsFree) {
            if (previousWasFree) {
                return false;
            }

            physicalFreeCount++;
        }

        previousWasFree = currentIsFree;
        previous = current;

        address += HEADER_SIZE + size;
    }

    if (address != end || previous != heapState.lastPhysicalBlock) {
        return false;
    }

    /* Validate the free list independently. */
    size_t listedFreeCount = 0;

    block *current = heapState.freeListHead;
    previous = NULL;

    while (current != NULL) {
        if (listedFreeCount >= physicalFreeCount) {
            return false;
        }

        uintptr_t blockAddress = (uintptr_t)current;

        if (blockAddress > UINTPTR_MAX - HEADER_SIZE) {
            return false;
        }

        block *validated = findPhysicalBlockByPayload((void *)(blockAddress + HEADER_SIZE));

        if (validated == NULL || validated != current || !isBlockFree(validated)) {
            return false;
        }

        if (!hasValidFreePoison(validated)) {
            return false;
        }

        FreeLinks *links = getFreeLinks(validated);

        if (links->previousFree != previous) {
            return false;
        }

        listedFreeCount++;

        previous = current;
        current = links->nextFree;
    }

    return listedFreeCount == physicalFreeCount && physicalBlockCount == getBlockIndexCount();
}

bool getBlockOffset(const block *current, size_t *offset)
{
    if (current == NULL || offset == NULL || heapState.initialProgramBreak == NULL ||
        heapState.programBreak == NULL) {
        return false;
    }

    uintptr_t start = (uintptr_t)heapState.initialProgramBreak;
    uintptr_t end = (uintptr_t)heapState.programBreak;
    uintptr_t address = (uintptr_t)current;

    if (start >= end) {
        return false;
    }

    size_t padding = (ALIGNMENT - start % ALIGNMENT) % ALIGNMENT;

    if (padding >= end - start) {
        return false;
    }

    start += padding;

    if (address < start || address >= end || address % ALIGNMENT != 0 ||
        end - address < HEADER_SIZE + MIN_PAYLOAD_SIZE) {
        return false;
    }

    *offset = address - start;

    return true;
}

_Noreturn void reportBlockIndexError(void)
{
    static const char message[] = "HMM: block index inconsistency detected\n";

    reportHeapError(message, sizeof(message) - 1);
}

void trackPhysicalBlock(block *current)
{
    size_t offset;

    if (!getBlockOffset(current, &offset) || !registerBlockOffset(offset) ||
        !setBlockIndexAllocated(offset, !isBlockFree(current))) {
        reportBlockIndexError();
    }
}

void untrackPhysicalBlock(block *current)
{
    size_t offset;

    if (!getBlockOffset(current, &offset) || !unregisterBlockOffset(offset)) {
        reportBlockIndexError();
    }
}

static block *findIndexedHeader(uintptr_t address, uintptr_t end)
{
    block *current = (block *)address;
    size_t offset;

    if (!getBlockOffset(current, &offset) || !isRegisteredBlockOffset(offset) ||
        !hasValidBlockLayout(address, end)) {
        return NULL;
    }

    bool indexedAllocated;

    if (!getBlockIndexAllocationState(offset, &indexedAllocated) ||
        indexedAllocated != !isBlockFree(current)) {
        return NULL;
    }

    return current;
}

block *findIndexedBlockByPayload(const void *payload)
{
    if (payload == NULL || heapState.initialProgramBreak == NULL ||
        heapState.programBreak == NULL) {
        return NULL;
    }

    uintptr_t target = (uintptr_t)payload;
    uintptr_t end = (uintptr_t)heapState.programBreak;

    if (target < HEADER_SIZE || target >= end || target % ALIGNMENT != 0 || end % ALIGNMENT != 0) {
        return NULL;
    }

    void *actualBreak = sbrk(0);

    if (actualBreak == (void *)-1 || (uintptr_t)actualBreak < end) {
        return NULL;
    }

    uintptr_t address = target - HEADER_SIZE;

    block *current = findIndexedHeader(address, end);

    if (current == NULL) {
        return NULL;
    }

    size_t offset;

    if (!getBlockOffset(current, &offset)) {
        return NULL;
    }

    /* Validate the previous physical block. */
    block *previous = current->previousPhysical;

    if (offset == 0) {
        if (previous != NULL) {
            return NULL;
        }
    } else {
        uintptr_t previousAddress = (uintptr_t)previous;

        if (previous == NULL || previousAddress >= address) {
            return NULL;
        }

        block *validatedPrevious = findIndexedHeader(previousAddress, end);

        if (validatedPrevious == NULL) {
            return NULL;
        }

        uintptr_t previousEnd = previousAddress + HEADER_SIZE + getBlockSize(validatedPrevious);

        if (previousEnd != address) {
            return NULL;
        }
    }

    /* Validate the next physical block. */
    uintptr_t nextAddress = target + getBlockSize(current);

    if (nextAddress == end) {
        if (current != heapState.lastPhysicalBlock) {
            return NULL;
        }
    } else {
        if (current == heapState.lastPhysicalBlock) {
            return NULL;
        }

        block *next = findIndexedHeader(nextAddress, end);

        if (next == NULL || next->previousPhysical != current) {
            return NULL;
        }
    }

    return current;
}

void updateBlockAllocationState(block *current, bool allocated)
{
    size_t offset;
    bool indexedAllocated;

    if (!getBlockOffset(current, &offset) ||
        !getBlockIndexAllocationState(offset, &indexedAllocated) ||
        indexedAllocated != !isBlockFree(current) || !setBlockIndexAllocated(offset, allocated)) {
        reportBlockIndexError();
    }
}
