#ifndef HMM_INTERNAL_H
#define HMM_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>

#define HMM_INTERNAL __attribute__((visibility("hidden")))

#define HEAP_CHUNK_SIZE 4096
#define ALIGNMENT _Alignof(max_align_t)
#define HEADER_SIZE (((sizeof(block) + ALIGNMENT - 1) / ALIGNMENT) * ALIGNMENT)

typedef struct block {
    size_t size;
    bool isFree;

    struct block *previousPhysical;
    struct block *previousFree;
    struct block *nextFree;
} block;

typedef struct {
    unsigned char *initialProgramBreak;
    unsigned char *programBreak;

    block *freeListHead;
    block *lastPhysicalBlock;
} HeapState;

HMM_INTERNAL extern HeapState heapState;

static inline unsigned char *blockToPayload(block *current)
{
    return (unsigned char *)current + HEADER_SIZE;
}

static inline block *payloadToBlock(void *payload)
{
    return (block *)((unsigned char *)payload - HEADER_SIZE);
}

static inline block *getNextPhysicalBlock(block *current)
{
    unsigned char *nextAddress = blockToPayload(current) + current->size;

    if (nextAddress >= heapState.programBreak) {
        return NULL;
    }

    return (block *)nextAddress;
}

HMM_INTERNAL void insertFreeBlockAtFront(block *newBlock);
HMM_INTERNAL void removeFreeBlock(block *target);
HMM_INTERNAL block *findFirstFit(size_t size);

HMM_INTERNAL block *growHeap(size_t size);
HMM_INTERNAL void trimHeap(void);

#endif
