#include "hmmInternal.h"

void insertFreeBlockAtFront(block *newBlock)
{
    if (newBlock == NULL) {
        return;
    }

    FreeLinks *links = getFreeLinks(newBlock);

    links->previousFree = NULL;
    links->nextFree = heapState.freeListHead;

    if (heapState.freeListHead != NULL) {
        getFreeLinks(heapState.freeListHead)->previousFree = newBlock;
    }

    heapState.freeListHead = newBlock;
}

void removeFreeBlock(block *target)
{
    if (target == NULL) {
        return;
    }

    FreeLinks *links = getFreeLinks(target);

    block *previous = links->previousFree;
    block *next = links->nextFree;

    if (previous != NULL) {
        getFreeLinks(previous)->nextFree = next;
    } else {
        heapState.freeListHead = next;
    }

    if (next != NULL) {
        getFreeLinks(next)->previousFree = previous;
    }

    links->previousFree = NULL;
    links->nextFree = NULL;
}

block *findFirstFit(size_t size)
{
    block *current = heapState.freeListHead;

    while (current != NULL) {
        if (getBlockSize(current) >= size) {
            return current;
        }

        current = getFreeLinks(current)->nextFree;
    }

    return NULL;
}
