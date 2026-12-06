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

/* Zero denotes a zero-size request or an unrepresentable payload. */
static size_t requiredPayloadSize(size_t requested)
{
    if (requested == 0) {
        return 0;
    }

    size_t size = alignSize(getGuardedAllocationSize(requested));
    if (size == 0) {
        return 0;
    }

    return size < MIN_PAYLOAD_SIZE ? MIN_PAYLOAD_SIZE : size;
}

static bool canSplitBlock(const block *current, size_t size)
{
    size_t capacity = getBlockSize(current);

    return size <= capacity && capacity - size >= HEADER_SIZE + MIN_PAYLOAD_SIZE;
}

static void splitBlock(block *current, size_t size)
{
    if (!canSplitBlock(current, size)) {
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

static block *findOrGrowFreeBlock(size_t size)
{
    block *current = findFirstFit(size);

    return current != NULL ? current : growHeap(size);
}

/* The chosen block has already been removed from the free list. */
static void *finishAllocation(block *current, size_t requiredSize, size_t requested)
{
    splitBlock(current, requiredSize);
    markBlockAllocated(current);
    writeAllocationGuard(current, requested);

    return blockToPayload(current);
}

void *allocUnlocked(size_t size)
{
    size_t alignedSize = requiredPayloadSize(size);
    if (alignedSize == 0) {
        return NULL;
    }

    block *current = findOrGrowFreeBlock(alignedSize);

    if (current == NULL) {
        return NULL;
    }

    removeFreeBlock(current);
    return finishAllocation(current, alignedSize, size);
}

void *alignedAllocUnlocked(size_t alignment, size_t size)
{
    if (alignment == 0 || (alignment & (alignment - 1)) != 0 || size == 0) {
        return NULL;
    }

    if (alignment <= ALIGNMENT) {
        return allocUnlocked(size);
    }

    size_t alignedSize = requiredPayloadSize(size);
    if (alignedSize == 0) {
        return NULL;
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

    block *current = findOrGrowFreeBlock(searchSize);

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

    return finishAllocation(current, alignedSize, size);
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
    size_t requiredSize = requiredPayloadSize(requested);
    if (requiredSize == 0) {
        return false;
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
    size_t requiredSize = requiredPayloadSize(requested);

    /* Avoid creating a remainder too small to represent a valid free block. */
    if (!canSplitBlock(current, requiredSize)) {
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
