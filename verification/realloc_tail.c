#define _DEFAULT_SOURCE

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "Hmm.h"
#include "hmmInternal.h"

static void verifyData(const unsigned char *ptr, size_t size, unsigned char pattern)
{
    for (size_t index = 0; index < size; index++) {
        assert(ptr[index] == pattern);
    }
}

static void testDirectTailExpansion(void)
{
    void *initialBreak = sbrk(0);

    size_t guardOverhead = getGuardedAllocationSize(1) - 1;

    size_t initialSize = HEAP_CHUNK_SIZE - HEADER_SIZE - guardOverhead;

    unsigned char *ptr = HmmAlloc(initialSize);

    assert(ptr != NULL);

    block *current = payloadToBlock(ptr);

    assert(current == heapState.lastPhysicalBlock);
    assert(getNextPhysicalBlock(current) == NULL);

    memset(ptr, 0xAB, initialSize);

    uintptr_t oldBreak = (uintptr_t)sbrk(0);

    size_t newSize = initialSize + 8192;

    unsigned char *resized = hmmReAlloc(ptr, newSize);

    assert(resized == ptr);
    assert((uintptr_t)sbrk(0) > oldBreak);
    assert(hmmSize(resized) >= newSize);

    verifyData(resized, initialSize, 0xAB);

    memset(resized, 0xCD, newSize);

    assert(validateHeap());

    HmmFree(resized);

    assert(validateHeap());
    assert(sbrk(0) == initialBreak);
}

static void testTrailingFreeNeighbor(void)
{
    void *initialBreak = sbrk(0);

    unsigned char *ptr = HmmAlloc(128);

    assert(ptr != NULL);

    memset(ptr, 0xEF, 128);

    block *current = payloadToBlock(ptr);
    block *next = getNextPhysicalBlock(current);

    assert(next != NULL);
    assert(isBlockFree(next));
    assert(next == heapState.lastPhysicalBlock);

    uintptr_t oldBreak = (uintptr_t)sbrk(0);

    size_t newSize = 3 * HEAP_CHUNK_SIZE;

    unsigned char *resized = hmmReAlloc(ptr, newSize);

    assert(resized == ptr);
    assert((uintptr_t)sbrk(0) > oldBreak);
    assert(hmmSize(resized) >= newSize);

    verifyData(resized, 128, 0xEF);

    memset(resized, 0xBC, newSize);

    assert(validateHeap());

    HmmFree(resized);

    assert(validateHeap());
    assert(sbrk(0) == initialBreak);
}

static void testRejectedTailExpansion(void)
{
    void *initialBreak = sbrk(0);

    size_t guardOverhead = getGuardedAllocationSize(1) - 1;

    size_t initialSize = HEAP_CHUNK_SIZE - HEADER_SIZE - guardOverhead;

    unsigned char *ptr = HmmAlloc(initialSize);

    assert(ptr != NULL);

    memset(ptr, 0xAB, initialSize);

    size_t oldSize = hmmSize(ptr);
    size_t oldCount = getBlockIndexCount();

    void *managedBreak = sbrk(0);

    /*
     * Simulate an external program-break modification.
     * This test is single-threaded and excludes libc
     * replacement wrappers.
     */
    assert(sbrk(HEAP_CHUNK_SIZE) == managedBreak);

    void *externalBreak = sbrk(0);

    assert(hmmReAlloc(ptr, initialSize + 8192) == NULL);

    assert(sbrk(0) == externalBreak);
    assert(hmmSize(ptr) == oldSize);
    assert(getBlockIndexCount() == oldCount);

    verifyData(ptr, initialSize, 0xAB);

    /*
     * Restore the break before normal heap cleanup.
     */
    assert(sbrk(-((intptr_t)HEAP_CHUNK_SIZE)) == externalBreak);

    assert(sbrk(0) == managedBreak);
    assert(validateHeap());

    HmmFree(ptr);

    assert(validateHeap());
    assert(sbrk(0) == initialBreak);
}

int main(void)
{
    testDirectTailExpansion();
    testTrailingFreeNeighbor();
    testRejectedTailExpansion();

    assert(getBlockIndexCapacity() == 0);

    puts("Direct trailing allocation expansion: PASS");
    puts("Trailing free neighbor expansion: PASS");
    puts("Original pointer preservation: PASS");
    puts("Positive sbrk growth: PASS");
    puts("Existing data preservation: PASS");
    puts("External program-break protection: PASS");
    puts("Failed realloc preserves original allocation: PASS");
    puts("Heap and bitmap integrity: PASS");
    puts("Complete heap release: PASS");

    printf("Header size: %zu bytes\n", (size_t)HEADER_SIZE);

    return 0;
}
