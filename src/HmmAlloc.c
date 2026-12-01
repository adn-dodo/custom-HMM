/*
    File : HmmAlloc.c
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

void *HmmAlloc(size_t size)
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

void *hmmCalloc(size_t nmemb, size_t size)
{
    if (size != 0 && nmemb > SIZE_MAX / size) {
        return NULL;
    }

    size_t total = nmemb * size;
    void *ptr = HmmAlloc(total);
    if (ptr == NULL) {
        return NULL;
    }

    memset(ptr, 0, total);
    return ptr;
}

void *hmmReAlloc(void *ptr, size_t reqSize)
{
    if (ptr == NULL) {
        return HmmAlloc(reqSize);
    }

    if (reqSize == 0) {
        HmmFree(ptr);
        return NULL;
    }

    block *current = requireAllocatedBlock(ptr);
    size_t oldSize = getCheckedUserSize(current);

    if (getUserCapacity(current) >= reqSize) {
        writeAllocationGuard(current, reqSize);
        return ptr;
    }

    void *newPtr = HmmAlloc(reqSize);
    if (newPtr == NULL) {
        return NULL;
    }

    memcpy(newPtr, ptr, oldSize);
    HmmFree(ptr);
    return newPtr;
}

size_t hmmSize(void *ptr)
{
    if (ptr == NULL) {
        return 0;
    }

    block *current = requireAllocatedBlock(ptr);
    return getCheckedUserSize(current);
}
