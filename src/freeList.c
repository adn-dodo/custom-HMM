#include "hmmInternal.h"

#include <stdint.h>

static _Noreturn void reportFreeListCorruption(void)
{
    static const char message[] = "HMM: free-list corruption detected\n";

    reportHeapError(message, sizeof(message) - 1);
}

static FreeLinks *requireFreeLinks(block *current)
{
    if (current == NULL) {
        reportFreeListCorruption();
    }

    uintptr_t address = (uintptr_t)current;

    if (address > UINTPTR_MAX - HEADER_SIZE) {
        reportFreeListCorruption();
    }

    void *payload = (void *)(address + HEADER_SIZE);

    block *validated = findIndexedBlockByPayload(payload);

    if (validated == NULL || validated != current || !isBlockFree(validated)) {
        reportFreeListCorruption();
    }

    return getFreeLinks(validated);
}

static FreeLinks *validateLinkedBlock(block *current)
{
    FreeLinks *links = requireFreeLinks(current);

    block *previous = links->previousFree;
    block *next = links->nextFree;

    if (previous == current || next == current) {
        reportFreeListCorruption();
    }

    if ((previous == NULL) != (current == heapState.freeListHead)) {
        reportFreeListCorruption();
    }

    if (previous != NULL) {
        FreeLinks *previousLinks = requireFreeLinks(previous);

        if (previousLinks->nextFree != current) {
            reportFreeListCorruption();
        }
    }

    if (next != NULL) {
        FreeLinks *nextLinks = requireFreeLinks(next);

        if (nextLinks->previousFree != current) {
            reportFreeListCorruption();
        }
    }

    return links;
}

void insertFreeBlockAtFront(block *newBlock)
{
    FreeLinks *links = requireFreeLinks(newBlock);

    block *head = heapState.freeListHead;

    if (newBlock == head) {
        reportFreeListCorruption();
    }

    FreeLinks *headLinks = NULL;

    if (head != NULL) {
        headLinks = validateLinkedBlock(head);
    }

    links->previousFree = NULL;
    links->nextFree = head;

    if (headLinks != NULL) {
        headLinks->previousFree = newBlock;
    }

    poisonFreePayloadFrom(newBlock, sizeof(FreeLinks));

    heapState.freeListHead = newBlock;
}

void removeFreeBlock(block *target)
{
    FreeLinks *links = validateLinkedBlock(target);

    checkFreePayload(target);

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
    block *previous = NULL;

    while (current != NULL) {
        FreeLinks *links = validateLinkedBlock(current);

        if (links->previousFree != previous) {
            reportFreeListCorruption();
        }

        if (getBlockSize(current) >= size) {
            return current;
        }

        previous = current;
        current = links->nextFree;
    }

    return NULL;
}
