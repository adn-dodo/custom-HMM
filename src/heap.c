#define _DEFAULT_SOURCE

#include "hmmInternal.h"

#include <stdint.h>
#include <unistd.h>

#define TRIM_THRESHOLD (2 * HEAP_CHUNK_SIZE)

HeapState heapState = {0};

static unsigned char *increaseProgramBreak(size_t size)
{
    if (size == 0 || size > (size_t)INTPTR_MAX) {
        return NULL;
    }

    void *currentBreak = sbrk(0);
    if (currentBreak == (void *)-1) {
        return NULL;
    }

    // Never extend our blocks over memory another allocator added.
    if (heapState.programBreak != NULL && currentBreak != heapState.programBreak) {
        return NULL;
    }

    size_t padding = 0;
    if (heapState.programBreak == NULL) {
        padding = (ALIGNMENT - ((uintptr_t)currentBreak % ALIGNMENT)) % ALIGNMENT;
        if (size > (size_t)INTPTR_MAX - padding) {
            return NULL;
        }
    }

    bool initialGrowth = heapState.programBreak == NULL;
    size_t existingBytes = 0;

    if (!initialGrowth) {
        uintptr_t initialAddress = (uintptr_t)heapState.initialProgramBreak;

        uintptr_t currentAddress = (uintptr_t)currentBreak;

        if (currentAddress < initialAddress) {
            return NULL;
        }

        existingBytes = currentAddress - initialAddress;
    }

    if (size > SIZE_MAX - existingBytes || !reserveBlockIndex(existingBytes + size)) {
        return NULL;
    }

    void *oldBreak = sbrk((intptr_t)(size + padding));
    if (oldBreak == (void *)-1) {
        if (initialGrowth && !releaseBlockIndex()) {
            reportBlockIndexError();
        }

        return NULL;
    }

    unsigned char *start = (unsigned char *)oldBreak + padding;

    if (heapState.programBreak == NULL) {
        heapState.initialProgramBreak = (unsigned char *)oldBreak;
    }

    heapState.programBreak = start + size;
    return start;
}

static void validateHeapTail(void)
{
    block *last = heapState.lastPhysicalBlock;

    if (last == NULL) {
        if (heapState.initialProgramBreak == NULL && heapState.programBreak == NULL &&
            heapState.freeListHead == NULL && getBlockIndexCount() == 0) {
            return;
        }
    } else {
        uintptr_t address = (uintptr_t)last;

        if (address <= UINTPTR_MAX - HEADER_SIZE) {
            void *payload = (void *)(address + HEADER_SIZE);

            if (findIndexedBlockByPayload(payload) == last) {
                return;
            }
        }
    }

    static const char message[] = "HMM: corrupted heap tail\n";

    reportHeapError(message, sizeof(message) - 1);
}

block *growHeap(size_t size)
{
    validateHeapTail();
    size_t required;

    if (heapState.lastPhysicalBlock != NULL && isBlockFree(heapState.lastPhysicalBlock)) {
        if (getBlockSize(heapState.lastPhysicalBlock) >= size) {
            return heapState.lastPhysicalBlock;
        }

        required = size - getBlockSize(heapState.lastPhysicalBlock);
    } else {
        if (size > (size_t)INTPTR_MAX - HEADER_SIZE) {
            return NULL;
        }

        required = size + HEADER_SIZE;
    }

    size_t chunks = required / HEAP_CHUNK_SIZE;
    if (required % HEAP_CHUNK_SIZE != 0) {
        chunks++;
    }

    if (chunks > (size_t)INTPTR_MAX / HEAP_CHUNK_SIZE) {
        return NULL;
    }

    size_t growthSize = chunks * HEAP_CHUNK_SIZE;
    size_t oldTailSize = 0;

    if (heapState.lastPhysicalBlock != NULL && isBlockFree(heapState.lastPhysicalBlock)) {
        checkFreePayload(heapState.lastPhysicalBlock);
        oldTailSize = getBlockSize(heapState.lastPhysicalBlock);
    }

    unsigned char *start = increaseProgramBreak(growthSize);
    if (start == NULL) {
        return NULL;
    }

    if (heapState.lastPhysicalBlock != NULL && isBlockFree(heapState.lastPhysicalBlock)) {
        setBlockSize(heapState.lastPhysicalBlock,
                     getBlockSize(heapState.lastPhysicalBlock) + (growthSize));
        poisonFreePayloadFrom(heapState.lastPhysicalBlock, oldTailSize);
        return heapState.lastPhysicalBlock;
    }

    block *newBlock = (block *)start;
    initializeBlockSizeAndFlags(newBlock, growthSize - HEADER_SIZE);
    newBlock->previousPhysical = heapState.lastPhysicalBlock;

    heapState.lastPhysicalBlock = newBlock;
    trackPhysicalBlock(newBlock);
    insertFreeBlockAtFront(newBlock);
    return newBlock;
}

bool extendAllocatedTail(block *current, size_t requiredSize)
{
    validateHeapTail();

    if (current != heapState.lastPhysicalBlock || isBlockFree(current)) {
        return false;
    }

    size_t currentSize = getBlockSize(current);

    if (requiredSize <= currentSize) {
        return true;
    }

    size_t required = requiredSize - currentSize;

    size_t chunks = required / HEAP_CHUNK_SIZE;

    if (required % HEAP_CHUNK_SIZE != 0) {
        chunks++;
    }

    if (chunks > (size_t)INTPTR_MAX / HEAP_CHUNK_SIZE) {
        return false;
    }

    size_t growthSize = chunks * HEAP_CHUNK_SIZE;

    if (growthSize > SIZE_MAX - currentSize) {
        return false;
    }

    if (increaseProgramBreak(growthSize) == NULL) {
        return false;
    }

    setBlockSize(current, currentSize + growthSize);

    return true;
}

void trimHeap(void)
{
    validateHeapTail();

    if (heapState.lastPhysicalBlock != NULL && isBlockFree(heapState.lastPhysicalBlock)) {
        checkFreePayload(heapState.lastPhysicalBlock);
    }
    if (heapState.lastPhysicalBlock == NULL || !isBlockFree(heapState.lastPhysicalBlock)) {
        return;
    }

    void *currentBreak = sbrk(0);
    if (currentBreak == (void *)-1 || currentBreak != heapState.programBreak) {
        return;
    }

    // Everything is free: return the entire arena, including alignment padding.
    if (heapState.lastPhysicalBlock->previousPhysical == NULL) {
        size_t released =
            (uintptr_t)heapState.programBreak - (uintptr_t)heapState.initialProgramBreak;
        if (released > (size_t)INTPTR_MAX) {
            return;
        }

        block *last = heapState.lastPhysicalBlock;
        removeFreeBlock(last);
        if (sbrk(-((intptr_t)released)) == (void *)-1) {
            insertFreeBlockAtFront(last);
            return;
        }

        if (!releaseBlockIndex()) {
            reportBlockIndexError();
        }

        heapState.lastPhysicalBlock = NULL;
        heapState.programBreak = NULL;
        heapState.initialProgramBreak = NULL;
        return;
    }
    // Release complete chunks, retaining a valid trailing free block if needed.
    size_t total = HEADER_SIZE + getBlockSize(heapState.lastPhysicalBlock);
    if (total < TRIM_THRESHOLD) {
        return;
    }

    size_t released = (total / HEAP_CHUNK_SIZE) * HEAP_CHUNK_SIZE;
    size_t remaining = total - released;

    if (remaining > 0 && remaining < HEADER_SIZE + MIN_PAYLOAD_SIZE) {
        released -= HEAP_CHUNK_SIZE;
        remaining += HEAP_CHUNK_SIZE;
    }

    if (released < TRIM_THRESHOLD || released > (size_t)INTPTR_MAX) {
        return;
    }

    block *last = heapState.lastPhysicalBlock;
    block *previous = last->previousPhysical;

    if (remaining == 0) {
        removeFreeBlock(last);
        untrackPhysicalBlock(last);
    }

    if (sbrk(-((intptr_t)released)) == (void *)-1) {
        if (remaining == 0) {
            trackPhysicalBlock(last);
            insertFreeBlockAtFront(last);
        }
        return;
    }

    if (remaining == 0) {
        heapState.lastPhysicalBlock = previous;
    } else {
        setBlockSize(heapState.lastPhysicalBlock, remaining - HEADER_SIZE);
    }

    heapState.programBreak -= released;
}
