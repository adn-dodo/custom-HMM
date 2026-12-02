/*
    File : allocUnlocked.c
    Desc : Heap Memory Manager allocation functions
*/

#include "Hmm.h"
#include "hmmInternal.h"
#include <stdint.h>
#include <string.h>

static size_t alignSize(size_t size)
{
    if (size > SIZE_MAX - (ALIGNMENT - 1)) {
        return 0;
    }

    return ((size + ALIGNMENT - 1) / ALIGNMENT) * ALIGNMENT;
}

static void splitBlock(block *current, size_t size)
{
    if (getBlockSize(current) - size < HEADER_SIZE + MIN_PAYLOAD_SIZE) {
        return;
    }

    block *next = getNextPhysicalBlock(current);
    block *remaining = (block *)(blockToPayload(current) + size);

    initializeBlockSizeAndFlags(remaining, getBlockSize(current) - size - HEADER_SIZE);

    remaining->previousPhysical = current;

    if (next != NULL) {
        next->previousPhysical = remaining;
    } else {
        heapState.lastPhysicalBlock = remaining;
    }

    setBlockSize(current, size);

    trackPhysicalBlock(remaining);
    insertFreeBlockAtFront(remaining);
}

void *allocUnlocked(size_t size)
{
    if (size == 0) {
        return NULL;
    }

    size_t requiredSize = getGuardedAllocationSize(size);
    size_t alignedSize = alignSize(requiredSize);
    if (alignedSize == 0) {
        return NULL;
    }

    if (alignedSize < MIN_PAYLOAD_SIZE) {
        alignedSize = MIN_PAYLOAD_SIZE;
    }

    block *current = findFirstFit(alignedSize);

    if (current == NULL) {
        current = growHeap(alignedSize);
    }

    if (current == NULL) {
        return NULL;
    }

    removeFreeBlock(current);
    splitBlock(current, alignedSize);
    markBlockAllocated(current);
    writeAllocationGuard(current, size);

    return blockToPayload(current);
}

void *alignedAllocUnlocked(size_t alignment, size_t size)
{
    if (alignment == 0 || (alignment & (alignment - 1)) != 0 || size == 0) {
        return NULL;
    }

    if (alignment <= ALIGNMENT) {
        return allocUnlocked(size);
    }

    size_t requiredSize = getGuardedAllocationSize(size);
    size_t alignedSize = alignSize(requiredSize);

    if (alignedSize == 0) {
        return NULL;
    }

    if (alignedSize < MIN_PAYLOAD_SIZE) {
        alignedSize = MIN_PAYLOAD_SIZE;
    }

    const size_t minimumBlockSize = HEADER_SIZE + MIN_PAYLOAD_SIZE;

    /*
     * Reserve enough room for alignment adjustment
     * and a valid leading free block.
     */
    if (alignment > SIZE_MAX - minimumBlockSize) {
        return NULL;
    }

    size_t extra = alignment + minimumBlockSize;

    if (alignedSize > SIZE_MAX - extra) {
        return NULL;
    }

    size_t searchSize = alignedSize + extra;

    block *current = findFirstFit(searchSize);

    if (current == NULL) {
        current = growHeap(searchSize);
    }

    if (current == NULL) {
        return NULL;
    }

    uintptr_t address = (uintptr_t)blockToPayload(current);

    size_t leadingSize = (alignment - (address & (alignment - 1))) & (alignment - 1);

    /*
     * Do not create a prefix too small to contain
     * a valid free block.
     */
    if (leadingSize != 0 && leadingSize < minimumBlockSize) {
        leadingSize += alignment;
    }

    removeFreeBlock(current);

    if (leadingSize != 0) {
        block *prefix = current;

        splitBlock(prefix, leadingSize - HEADER_SIZE);

        current = getNextPhysicalBlock(prefix);

        removeFreeBlock(current);
        insertFreeBlockAtFront(prefix);
    }

    splitBlock(current, alignedSize);

    markBlockAllocated(current);
    writeAllocationGuard(current, size);

    return blockToPayload(current);
}

void *callocUnlocked(size_t nmemb, size_t size)
{
    if (size != 0 && nmemb > SIZE_MAX / size) {
        return NULL;
    }

    size_t total = nmemb * size;
    void *ptr = allocUnlocked(total);
    if (ptr == NULL) {
        return NULL;
    }

    memset(ptr, 0, total);
    return ptr;
}

static bool tryExpandInPlace(block *current, size_t requested)
{
    size_t requiredSize = alignSize(getGuardedAllocationSize(requested));

    if (requiredSize == 0) {
        return false;
    }

    if (requiredSize < MIN_PAYLOAD_SIZE) {
        requiredSize = MIN_PAYLOAD_SIZE;
    }

    block *next = getNextPhysicalBlock(current);

    /*
     * Case 1: the allocated block is already
     * at the program break.
     */
    if (next == NULL) {
        if (!extendAllocatedTail(current, requiredSize)) {
            return false;
        }
    } else {
        /*
         * Case 2: expand into a free successor.
         */
        if (!isBlockFree(next)) {
            return false;
        }

        size_t combinedSize = getBlockSize(current) + HEADER_SIZE + getBlockSize(next);

        if (combinedSize < requiredSize) {
            /*
             * Only a trailing free block can be
             * extended directly.
             */
            if (next != heapState.lastPhysicalBlock) {
                return false;
            }

            size_t requiredNeighborSize = requiredSize - getBlockSize(current) - HEADER_SIZE;

            if (growHeap(requiredNeighborSize) == NULL) {
                return false;
            }
        }

        removeFreeBlock(next);
        mergePhysicalBlocks(current, next);
    }

    splitBlock(current, requiredSize);

    writeAllocationGuard(current, requested);

    return true;
}

static void shrinkInPlace(block *current, size_t requested)
{
    size_t requiredSize = alignSize(getGuardedAllocationSize(requested));

    if (requiredSize < MIN_PAYLOAD_SIZE) {
        requiredSize = MIN_PAYLOAD_SIZE;
    }

    /*
     * Avoid creating a remainder too small to
     * represent a valid free block.
     */
    if (getBlockSize(current) - requiredSize < HEADER_SIZE + MIN_PAYLOAD_SIZE) {
        writeAllocationGuard(current, requested);
        return;
    }

    /*
     * Absorb an existing free successor before
     * splitting to preserve the coalescing invariant.
     */
    block *next = getNextPhysicalBlock(current);

    if (next != NULL && isBlockFree(next)) {
        removeFreeBlock(next);
        mergePhysicalBlocks(current, next);
    }

    splitBlock(current, requiredSize);

    writeAllocationGuard(current, requested);

    trimHeap();
}

void *reallocUnlocked(void *ptr, size_t reqSize)
{
    if (ptr == NULL) {
        return allocUnlocked(reqSize);
    }

    if (reqSize == 0) {
        freeUnlocked(ptr);
        return NULL;
    }

    block *current = requireAllocatedBlock(ptr);
    size_t oldSize = getCheckedUserSize(current);

    if (getUserCapacity(current) >= reqSize) {
        shrinkInPlace(current, reqSize);
        return ptr;
    }

    if (tryExpandInPlace(current, reqSize)) {
        return ptr;
    }

    void *newPtr = allocUnlocked(reqSize);
    if (newPtr == NULL) {
        return NULL;
    }

    memcpy(newPtr, ptr, oldSize);
    freeUnlocked(ptr);
    return newPtr;
}

size_t sizeUnlocked(void *ptr)
{
    if (ptr == NULL) {
        return 0;
    }

    block *current = requireAllocatedBlock(ptr);
    return getCheckedUserSize(current);
}
