#include "hmmInternal.h"

void insertFreeBlockAtFront(block *newBlock)
{
    if (newBlock == NULL) {
        return;
    }
    newBlock->previousFree = NULL;
    newBlock->nextFree = heapState.freeListHead;
    if (heapState.freeListHead != NULL) {
        heapState.freeListHead->previousFree = newBlock;
    }
    heapState.freeListHead = newBlock;
}

void removeFreeBlock(block *target)
{
    if (target == NULL) {
        return;
    }

    if (target->previousFree != NULL) {
        target->previousFree->nextFree = target->nextFree;
    } else {
        heapState.freeListHead = target->nextFree;
    }

    if (target->nextFree != NULL) {
        target->nextFree->previousFree = target->previousFree;
    }

    target->previousFree = NULL;
    target->nextFree = NULL;
}

block *findFirstFit(size_t size)
{
    block *current = heapState.freeListHead;

    while (current != NULL) {
        if (current->size >= size) {
            return current;
        }

        current = current->nextFree;
    }

    return NULL;
}
