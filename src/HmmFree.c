/*
    File : HmmFree.c
    Desc : Heap Memory Manager free function
*/

#include "Hmm.h"
#include "hmmInternal.h"

static void mergePhysicalBlocks(block *left, block *right)
{
    left->size += HEADER_SIZE + right->size;

    block *after = getNextPhysicalBlock(left);

    if (after != NULL) {
        after->previousPhysical = left;
    } else {
        heapState.lastPhysicalBlock = left;
    }
}

void HmmFree(void *ptr)
{
    if (ptr == NULL) {
        return;
    }

    block *current = payloadToBlock(ptr);

    if (current->isFree) {
        return;
    }

    current->isFree = true;

    block *next = getNextPhysicalBlock(current);

    if (next != NULL && next->isFree) {
        removeFreeBlock(next);
        mergePhysicalBlocks(current, next);
    }

    block *previous = current->previousPhysical;

    if (previous != NULL && previous->isFree) {
        removeFreeBlock(previous);
        mergePhysicalBlocks(previous, current);
        current = previous;
    }

    insertFreeBlockAtFront(current);
    trimHeap();
}
