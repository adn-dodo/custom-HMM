/* Recorded result: PASS in the isolated comment-audit run (make verify).
 * Re-run the test to determine the current result. */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "Hmm.h"
#include "hmmInternal.h"

/*
 * Purpose: Verify that the full diagnostic validator recognizes structural faults.
 * Logic: Keep two guarded free blocks, alter one invariant at a time and restore it.
 * Expected result: Each injected fault is rejected; the restored heap validates.
 */
int main(void)
{
    /* An empty heap must validate before constructing a normal heap. */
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

    /* Set an impossibly large block size; validation must reject it and accept the
     * restored header. */
    size_t savedMetadata = firstBlock->sizeAndFlags;

    setBlockSize(firstBlock, SIZE_MAX & ~BLOCK_FLAG_MASK);

    assert(!validateHeap());

    firstBlock->sizeAndFlags = savedMetadata;
    assert(validateHeap());

    /* Remove the guard predecessor; validation must reject the broken physical chain. */
    block *savedPrevious = guardBlock->previousPhysical;

    guardBlock->previousPhysical = NULL;

    assert(!validateHeap());

    guardBlock->previousPhysical = savedPrevious;
    assert(validateHeap());

    /* Mark the live guard free between free blocks; validation must reject the non-
     * coalesced state. */
    markBlockFree(guardBlock);

    assert(!validateHeap());

    markBlockAllocated(guardBlock);
    assert(validateHeap());

    /* Hide the free list by clearing its head; validation must reject missing free
     * blocks. */
    block *savedHead = heapState.freeListHead;

    heapState.freeListHead = NULL;

    assert(!validateHeap());

    heapState.freeListHead = savedHead;
    assert(validateHeap());

    /* Make the head link to itself; validation must reject the cycle. */
    FreeLinks *headLinks = getFreeLinks(savedHead);
    block *savedNext = headLinks->nextFree;

    headLinks->nextFree = savedHead;

    assert(!validateHeap());

    headLinks->nextFree = savedNext;
    assert(validateHeap());

    /* Point the cached tail at the first block; validation must reject the incorrect
     * boundary. */
    block *savedLast = heapState.lastPhysicalBlock;

    heapState.lastPhysicalBlock = firstBlock;

    assert(!validateHeap());

    heapState.lastPhysicalBlock = savedLast;
    assert(validateHeap());

    /* Set the successor size to an impossible value; reference lookup of the guard must
     * fail until restoration. */
    size_t savedSuccessorMetadata = secondBlock->sizeAndFlags;

    setBlockSize(secondBlock, SIZE_MAX & ~BLOCK_FLAG_MASK);

    assert(findPhysicalBlockByPayload(guard) == NULL);

    secondBlock->sizeAndFlags = savedSuccessorMetadata;

    assert(findPhysicalBlockByPayload(guard) == guardBlock);
    assert(validateHeap());

    /* Clear the successor predecessor; reference lookup must reject the guard until the
     * link is restored. */
    block *savedSuccessorPrevious = secondBlock->previousPhysical;

    secondBlock->previousPhysical = NULL;

    assert(findPhysicalBlockByPayload(guard) == NULL);

    secondBlock->previousPhysical = savedSuccessorPrevious;

    assert(findPhysicalBlockByPayload(guard) == guardBlock);
    assert(validateHeap());

    /* Set unused low flag bits if available; both reference lookup and full validation
     * must reject them until restored. */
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

    /* Final cleanup must leave the tracked break and free list empty. */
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
