#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "Hmm.h"
#include "hmmInternal.h"

static void testAllocatedBlockCorruption(void)
{
    void *first = HmmAlloc(64);
    void *middle = HmmAlloc(64);
    void *guard = HmmAlloc(64);

    assert(first && middle && guard);

    block *current = payloadToBlock(middle);

    size_t offset;
    bool allocated;

    assert(getBlockOffset(current, &offset));

    assert(getBlockIndexAllocationState(offset, &allocated));
    assert(allocated);
    assert(!isBlockFree(current));

    size_t savedMetadata = current->sizeAndFlags;

    /*
     * Deliberately bypass markBlockFree().
     * Simulate corruption of the header only.
     */
    current->sizeAndFlags |= BLOCK_FREE_FLAG;

    assert(findIndexedBlockByPayload(middle) == NULL);
    assert(!validateHeap());

    current->sizeAndFlags = savedMetadata;

    assert(findIndexedBlockByPayload(middle) == current);
    assert(validateHeap());

    HmmFree(first);
    HmmFree(middle);
    HmmFree(guard);

    assert(validateHeap());
}

static void testFreeBlockCorruption(void)
{
    void *first = HmmAlloc(64);
    void *middle = HmmAlloc(64);
    void *guard = HmmAlloc(64);

    assert(first && middle && guard);

    block *current = payloadToBlock(middle);
    uintptr_t middleAddress = (uintptr_t)middle;

    size_t offset;
    bool allocated;

    assert(getBlockOffset(current, &offset));

    HmmFree(middle);

    assert(getBlockIndexAllocationState(offset, &allocated));
    assert(!allocated);
    assert(isBlockFree(current));

    size_t savedMetadata = current->sizeAndFlags;

    /* Simulate a free block falsely marked as allocated. */
    current->sizeAndFlags &= ~BLOCK_FREE_FLAG;

    assert(findIndexedBlockByPayload((void *)middleAddress) == NULL);

    assert(!validateHeap());

    current->sizeAndFlags = savedMetadata;

    assert(validateHeap());

    void *reused = HmmAlloc(64);

    assert(reused != NULL);
    assert((uintptr_t)reused == middleAddress);

    assert(getBlockIndexAllocationState(offset, &allocated));
    assert(allocated);

    HmmFree(reused);
    HmmFree(first);
    HmmFree(guard);

    assert(validateHeap());
}

static void testIndexStateCorruption(void)
{
    void *ptr = HmmAlloc(64);

    assert(ptr != NULL);

    block *current = payloadToBlock(ptr);
    size_t offset;

    assert(getBlockOffset(current, &offset));

    /* Deliberately modify only the independent index. */
    assert(setBlockIndexAllocated(offset, false));

    assert(findIndexedBlockByPayload(ptr) == NULL);
    assert(!validateHeap());

    assert(setBlockIndexAllocated(offset, true));

    assert(findIndexedBlockByPayload(ptr) == current);
    assert(validateHeap());

    HmmFree(ptr);

    assert(validateHeap());
    assert(getBlockIndexCapacity() == 0);
}

int main(void)
{
    testAllocatedBlockCorruption();
    testFreeBlockCorruption();
    testIndexStateCorruption();

    puts("Allocated block flag corruption: PASS");
    puts("Free block flag corruption: PASS");
    puts("Independent index corruption: PASS");
    puts("Allocation-state synchronization: PASS");
    puts("State synchronization during reuse: PASS");
    puts("Final heap integrity: PASS");

    printf("Header size: %zu bytes\n", (size_t)HEADER_SIZE);

    return 0;
}
