#ifndef HMM_INTERNAL_H
#define HMM_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>

#define HMM_INTERNAL __attribute__((visibility("hidden")))

#define HEAP_CHUNK_SIZE 4096
#define ALIGNMENT _Alignof(max_align_t)

#define BLOCK_FREE_FLAG ((size_t)1)
#define BLOCK_FLAG_MASK ((size_t)ALIGNMENT - 1)

_Static_assert(ALIGNMENT >= 2, "Alignment must provide at least one flag bit");

_Static_assert((ALIGNMENT & (ALIGNMENT - 1)) == 0, "Alignment must be a power of two");

_Static_assert(HEAP_CHUNK_SIZE % ALIGNMENT == 0, "Heap chunks must preserve block alignment");

#define HEADER_SIZE (((sizeof(block) + ALIGNMENT - 1) / ALIGNMENT) * ALIGNMENT)

typedef struct block {
    size_t sizeAndFlags;

    struct block *previousPhysical;
} block;

typedef struct {
    block *previousFree;
    block *nextFree;
} FreeLinks;

#define MIN_PAYLOAD_SIZE (((sizeof(FreeLinks) + ALIGNMENT - 1) / ALIGNMENT) * ALIGNMENT)

_Static_assert(HEAP_CHUNK_SIZE >= HEADER_SIZE + MIN_PAYLOAD_SIZE,
               "Heap chunk must hold a valid free block");

typedef struct {
    unsigned char *initialProgramBreak;
    unsigned char *programBreak;

    block *freeListHead;
    block *lastPhysicalBlock;
} HeapState;

HMM_INTERNAL extern HeapState heapState;

static inline void initializeBlockSizeAndFlags(block *current, size_t size)
{
    current->sizeAndFlags = size | BLOCK_FREE_FLAG;
}

static inline size_t getBlockSize(const block *current)
{
    return current->sizeAndFlags & ~BLOCK_FLAG_MASK;
}

static inline void setBlockSize(block *current, size_t size)
{
    current->sizeAndFlags = size | (current->sizeAndFlags & BLOCK_FLAG_MASK);
}

static inline bool isBlockFree(const block *current)
{
    return (current->sizeAndFlags & BLOCK_FREE_FLAG) != 0;
}

HMM_INTERNAL void updateBlockAllocationState(block *current, bool allocated);

static inline void markBlockFree(block *current)
{
    updateBlockAllocationState(current, false);
    current->sizeAndFlags |= BLOCK_FREE_FLAG;
}

static inline void markBlockAllocated(block *current)
{
    updateBlockAllocationState(current, true);
    current->sizeAndFlags &= ~BLOCK_FREE_FLAG;
}

static inline unsigned char *blockToPayload(block *current)
{
    return (unsigned char *)current + HEADER_SIZE;
}

static inline FreeLinks *getFreeLinks(block *current)
{
    return (FreeLinks *)blockToPayload(current);
}

static inline block *payloadToBlock(void *payload)
{
    return (block *)((unsigned char *)payload - HEADER_SIZE);
}

static inline block *getNextPhysicalBlock(block *current)
{
    unsigned char *nextAddress = blockToPayload(current) + getBlockSize(current);

    if (nextAddress >= heapState.programBreak) {
        return NULL;
    }

    return (block *)nextAddress;
}

HMM_INTERNAL void insertFreeBlockAtFront(block *newBlock);
HMM_INTERNAL void removeFreeBlock(block *target);
HMM_INTERNAL block *findFirstFit(size_t size);

HMM_INTERNAL block *growHeap(size_t size);
HMM_INTERNAL bool extendAllocatedTail(block *current, size_t requiredSize);
HMM_INTERNAL void trimHeap(void);

HMM_INTERNAL block *findPhysicalBlockByPayload(const void *payload);

HMM_INTERNAL block *requireAllocatedBlock(const void *payload);
HMM_INTERNAL block *findIndexedBlockByPayload(const void *payload);
HMM_INTERNAL bool validateHeap(void);

/* Internal operations require exclusive heap access. */
HMM_INTERNAL void *allocUnlocked(size_t size);
HMM_INTERNAL void *alignedAllocUnlocked(size_t alignment, size_t size);
HMM_INTERNAL void *allocateAligned(size_t alignment, size_t size);
HMM_INTERNAL void freeUnlocked(void *ptr);
HMM_INTERNAL void mergePhysicalBlocks(block *left, block *right);
HMM_INTERNAL void *callocUnlocked(size_t nmemb, size_t size);
HMM_INTERNAL void *reallocUnlocked(void *ptr, size_t size);
HMM_INTERNAL size_t sizeUnlocked(void *ptr);

#ifndef HMM_ENABLE_POISON
#define HMM_ENABLE_POISON 0
#endif

HMM_INTERNAL void poisonFreePayloadFrom(block *current, size_t offset);
HMM_INTERNAL bool hasValidFreePoison(block *current);
HMM_INTERNAL void checkFreePayload(block *current);

#ifndef HMM_ENABLE_CANARIES
#define HMM_ENABLE_CANARIES 0
#endif

HMM_INTERNAL size_t getGuardedAllocationSize(size_t requested);
HMM_INTERNAL size_t getUserCapacity(const block *current);
HMM_INTERNAL size_t getCheckedUserSize(block *current);
HMM_INTERNAL bool hasValidAllocationGuard(block *current);
HMM_INTERNAL void writeAllocationGuard(block *current, size_t requested);

HMM_INTERNAL bool reserveBlockIndex(size_t heapBytes);
HMM_INTERNAL bool registerBlockOffset(size_t offset);
HMM_INTERNAL bool setBlockIndexAllocated(size_t offset, bool allocated);
HMM_INTERNAL bool getBlockIndexAllocationState(size_t offset, bool *allocated);
HMM_INTERNAL bool unregisterBlockOffset(size_t offset);
HMM_INTERNAL bool isRegisteredBlockOffset(size_t offset);
HMM_INTERNAL size_t getBlockIndexCapacity(void);
HMM_INTERNAL bool releaseBlockIndex(void);
HMM_INTERNAL size_t getBlockIndexCount(void);

HMM_INTERNAL bool getBlockOffset(const block *current, size_t *offset);
HMM_INTERNAL void trackPhysicalBlock(block *current);
HMM_INTERNAL void untrackPhysicalBlock(block *current);
HMM_INTERNAL _Noreturn void reportBlockIndexError(void);

HMM_INTERNAL _Noreturn void reportHeapError(const char *message, size_t length);

#endif
