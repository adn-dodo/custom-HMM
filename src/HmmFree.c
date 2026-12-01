/*
    File : freeUnlocked.c
    Desc : Heap Memory Manager free function
*/

#include "Hmm.h"
#include "hmmInternal.h"

static void mergePhysicalBlocks(block *left, block *right)
{
    untrackPhysicalBlock(right);

    setBlockSize(left, getBlockSize(left) + (HEADER_SIZE + getBlockSize(right)));

    block *after = getNextPhysicalBlock(left);

    if (after != NULL) {
        after->previousPhysical = left;
    } else {
        heapState.lastPhysicalBlock = left;
    }
}

void freeUnlocked(void *ptr)
{
    if (ptr == NULL) {
        return;
    }

    block *current = requireAllocatedBlock(ptr);
    (void)getCheckedUserSize(current);

    markBlockFree(current);

    block *next = getNextPhysicalBlock(current);

    if (next != NULL && isBlockFree(next)) {
        removeFreeBlock(next);
        mergePhysicalBlocks(current, next);
    }

    block *previous = current->previousPhysical;

    if (previous != NULL && isBlockFree(previous)) {
        removeFreeBlock(previous);
        mergePhysicalBlocks(previous, current);
        current = previous;
    }

    insertFreeBlockAtFront(current);
    trimHeap();
}
