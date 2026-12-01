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

    void *oldBreak = sbrk((intptr_t)(size + padding));
    if (oldBreak == (void *)-1) {
        return NULL;
    }

    unsigned char *start = (unsigned char *)oldBreak + padding;

    if (heapState.programBreak == NULL) {
        heapState.initialProgramBreak = (unsigned char *)oldBreak;
    }

    heapState.programBreak = start + size;
    return start;
}

block *growHeap(size_t size)
{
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
    unsigned char *start = increaseProgramBreak(growthSize);
    if (start == NULL) {
        return NULL;
    }

    if (heapState.lastPhysicalBlock != NULL && isBlockFree(heapState.lastPhysicalBlock)) {
        setBlockSize(heapState.lastPhysicalBlock,
                     getBlockSize(heapState.lastPhysicalBlock) + (growthSize));
        return heapState.lastPhysicalBlock;
    }

    block *newBlock = (block *)start;
    initializeBlockSizeAndFlags(newBlock, growthSize - HEADER_SIZE);
    newBlock->previousPhysical = heapState.lastPhysicalBlock;

    heapState.lastPhysicalBlock = newBlock;
    insertFreeBlockAtFront(newBlock);
    return newBlock;
}

void trimHeap(void)
{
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
    }

    if (sbrk(-((intptr_t)released)) == (void *)-1) {
        if (remaining == 0) {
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
