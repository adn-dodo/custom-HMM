#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "Hmm.h"
#include "hmmInternal.h"

int main(void)
{
    assert(validateHeap());

    unsigned char *first = HmmAlloc(64);
    unsigned char *guard = HmmAlloc(64);
    unsigned char *second = HmmAlloc(64);
    unsigned char *lastGuard = HmmAlloc(64);

    assert(first && guard && second && lastGuard);
    assert(validateHeap());

    block *firstBlock = payloadToBlock(first);
    block *guardBlock = payloadToBlock(guard);
    block *secondBlock = payloadToBlock(second);

    HmmFree(first);
    assert(validateHeap());

    HmmFree(second);
    assert(validateHeap());

    /* Corrupted block size. */
    size_t savedMetadata = firstBlock->sizeAndFlags;

    setBlockSize(firstBlock, SIZE_MAX & ~BLOCK_FLAG_MASK);

    assert(!validateHeap());

    firstBlock->sizeAndFlags = savedMetadata;
    assert(validateHeap());

    /* Incorrect physical backward link. */
    block *savedPrevious = guardBlock->previousPhysical;

    guardBlock->previousPhysical = NULL;

    assert(!validateHeap());

    guardBlock->previousPhysical = savedPrevious;
    assert(validateHeap());

    /* Adjacent free blocks. */
    markBlockFree(guardBlock);

    assert(!validateHeap());

    markBlockAllocated(guardBlock);
    assert(validateHeap());

    /* Disconnected free blocks. */
    block *savedHead = heapState.freeListHead;

    heapState.freeListHead = NULL;

    assert(!validateHeap());

    heapState.freeListHead = savedHead;
    assert(validateHeap());

    /* Free-list cycle. */
    FreeLinks *headLinks = getFreeLinks(savedHead);
    block *savedNext = headLinks->nextFree;

    headLinks->nextFree = savedHead;

    assert(!validateHeap());

    headLinks->nextFree = savedNext;
    assert(validateHeap());

    /* Incorrect last physical block. */
    block *savedLast = heapState.lastPhysicalBlock;

    heapState.lastPhysicalBlock = firstBlock;

    assert(!validateHeap());

    heapState.lastPhysicalBlock = savedLast;
    assert(validateHeap());

    /* Corrupted successor size. */
    size_t savedSuccessorMetadata = secondBlock->sizeAndFlags;

    setBlockSize(secondBlock, SIZE_MAX & ~BLOCK_FLAG_MASK);

    assert(findPhysicalBlockByPayload(guard) == NULL);

    secondBlock->sizeAndFlags = savedSuccessorMetadata;

    assert(findPhysicalBlockByPayload(guard) == guardBlock);
    assert(validateHeap());

    /* Corrupted successor backward link. */
    block *savedSuccessorPrevious = secondBlock->previousPhysical;

    secondBlock->previousPhysical = NULL;

    assert(findPhysicalBlockByPayload(guard) == NULL);

    secondBlock->previousPhysical = savedSuccessorPrevious;

    assert(findPhysicalBlockByPayload(guard) == guardBlock);
    assert(validateHeap());

    /* Unexpected reserved metadata flags. */
    size_t reservedFlags = BLOCK_FLAG_MASK & ~BLOCK_FREE_FLAG;

    if (reservedFlags != 0) {
        size_t savedGuardMetadata = guardBlock->sizeAndFlags;

        guardBlock->sizeAndFlags |= reservedFlags;

        assert(findPhysicalBlockByPayload(guard) == NULL);
        assert(!validateHeap());

        guardBlock->sizeAndFlags = savedGuardMetadata;

        assert(findPhysicalBlockByPayload(guard) == guardBlock);
        assert(validateHeap());
    }

    HmmFree(guard);
    assert(validateHeap());

    HmmFree(lastGuard);
    assert(validateHeap());

    assert(heapState.programBreak == NULL);
    assert(heapState.freeListHead == NULL);

    puts("Empty heap validation: PASS");
    puts("Normal heap validation: PASS");
    puts("Corrupted block size detection: PASS");
    puts("Physical link corruption detection: PASS");
    puts("Adjacent free block detection: PASS");
    puts("Disconnected free block detection: PASS");
    puts("Free-list cycle detection: PASS");
    puts("Last physical block validation: PASS");
    puts("Complete heap release validation: PASS");
    puts("Successor size validation: PASS");
    puts("Successor backward link validation: PASS");
    puts("Reserved metadata flags validation: PASS");

    return 0;
}
