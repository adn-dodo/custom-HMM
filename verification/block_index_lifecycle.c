#define _DEFAULT_SOURCE

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

#include "Hmm.h"
#include "hmmInternal.h"

static size_t getOffset(void *payload)
{
    size_t offset;

    assert(getBlockOffset(payloadToBlock(payload), &offset));

    return offset;
}

static void testSplittingAndCoalescing(void)
{
    assert(validateHeap());
    assert(getBlockIndexCount() == 0);

    void *first = HmmAlloc(64);
    void *second = HmmAlloc(64);
    void *guard = HmmAlloc(64);

    assert(first && second && guard);

    size_t firstOffset = getOffset(first);
    size_t secondOffset = getOffset(second);
    size_t guardOffset = getOffset(guard);

    assert(isRegisteredBlockOffset(firstOffset));
    assert(isRegisteredBlockOffset(secondOffset));
    assert(isRegisteredBlockOffset(guardOffset));
    assert(validateHeap());

    /* Freeing without merging preserves the block boundary. */
    HmmFree(second);

    assert(isRegisteredBlockOffset(secondOffset));
    assert(validateHeap());

    /* Merging removes the absorbed block boundary. */
    HmmFree(first);

    assert(isRegisteredBlockOffset(firstOffset));
    assert(!isRegisteredBlockOffset(secondOffset));
    assert(isRegisteredBlockOffset(guardOffset));
    assert(validateHeap());

    HmmFree(guard);

    assert(getBlockIndexCount() == 0);
    assert(getBlockIndexCapacity() == 0);
    assert(validateHeap());
}

static void testCompleteTrailingBlockTrim(void)
{
    void *guard = HmmAlloc(HEAP_CHUNK_SIZE - HEADER_SIZE);
    void *large = HmmAlloc(2 * HEAP_CHUNK_SIZE);

    assert(guard && large);

    size_t guardOffset = getOffset(guard);
    size_t largeOffset = getOffset(large);

    assert(validateHeap());

    HmmFree(large);

    assert(!isRegisteredBlockOffset(largeOffset));
    assert(isRegisteredBlockOffset(guardOffset));

    assert(getBlockIndexCount() == 1);
    assert(validateHeap());

    HmmFree(guard);

    assert(getBlockIndexCapacity() == 0);
    assert(validateHeap());
}

static void testPartialTrailingBlockTrim(void)
{
    void *guard = HmmAlloc(64);
    void *large = HmmAlloc(2 * HEAP_CHUNK_SIZE);

    assert(guard && large);

    size_t largeOffset = getOffset(large);

    uintptr_t before = (uintptr_t)sbrk(0);

    HmmFree(large);

    uintptr_t after = (uintptr_t)sbrk(0);

    assert(after < before);

    /* The partially trimmed free block still exists. */
    assert(isRegisteredBlockOffset(largeOffset));

    assert(getBlockIndexCount() == 2);
    assert(validateHeap());

    HmmFree(guard);

    assert(getBlockIndexCapacity() == 0);
    assert(validateHeap());
}

static void testExpansion(void)
{
    void *first = HmmAlloc(64);

    assert(first != NULL);

    size_t firstOffset = getOffset(first);
    size_t initialCapacity = getBlockIndexCapacity();

    void *large = HmmAlloc(600 * 1024);

    assert(large != NULL);
    assert(getBlockIndexCapacity() > initialCapacity);

    assert(isRegisteredBlockOffset(firstOffset));
    assert(isRegisteredBlockOffset(getOffset(large)));
    assert(validateHeap());

    HmmFree(large);
    assert(validateHeap());

    HmmFree(first);

    assert(getBlockIndexCount() == 0);
    assert(getBlockIndexCapacity() == 0);
    assert(validateHeap());
}

static void testIndexCorruption(void)
{
    void *ptr = HmmAlloc(64);

    assert(ptr != NULL);

    size_t offset = getOffset(ptr);

    /* Remove a legitimate physical block registration. */
    assert(unregisterBlockOffset(offset));
    assert(!validateHeap());

    trackPhysicalBlock(payloadToBlock(ptr));
    assert(validateHeap());

    /* Register an aligned address inside the payload. */
    size_t interiorOffset = offset + HEADER_SIZE;

    assert(registerBlockOffset(interiorOffset));
    assert(!validateHeap());

    assert(unregisterBlockOffset(interiorOffset));
    assert(validateHeap());

    HmmFree(ptr);

    assert(validateHeap());
}

static void testUnalignedInitialBreak(void)
{
    void *initialBreak = sbrk(0);

    assert(initialBreak != (void *)-1);
    assert(sbrk(1) == initialBreak);

    void *shiftedBreak = sbrk(0);

    void *ptr = HmmAlloc(64);

    assert(ptr != NULL);
    assert((uintptr_t)ptr % ALIGNMENT == 0);

    assert(getOffset(ptr) == 0);
    assert(isRegisteredBlockOffset(0));
    assert(validateHeap());

    HmmFree(ptr);

    assert(sbrk(0) == shiftedBreak);
    assert(getBlockIndexCapacity() == 0);

    assert(sbrk(-1) == shiftedBreak);
    assert(sbrk(0) == initialBreak);
}

int main(void)
{
    void *initialBreak = sbrk(0);

    assert(initialBreak != (void *)-1);

    testSplittingAndCoalescing();
    testCompleteTrailingBlockTrim();
    testPartialTrailingBlockTrim();
    testExpansion();
    testIndexCorruption();
    testUnalignedInitialBreak();

    assert(sbrk(0) == initialBreak);

    puts("Block registration during splitting: PASS");
    puts("Block removal during coalescing: PASS");
    puts("Complete trailing block trim: PASS");
    puts("Partial trailing block trim: PASS");
    puts("Bitmap expansion during allocation: PASS");
    puts("Missing bitmap entry detection: PASS");
    puts("Unexpected bitmap entry detection: PASS");
    puts("Unaligned initial break: PASS");
    puts("Complete bitmap release: PASS");
    puts("Complete program break restoration: PASS");

    return 0;
}
