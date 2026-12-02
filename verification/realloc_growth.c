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

static void testInPlaceGrowth(void)
{
    void *initialBreak = sbrk(0);

    unsigned char *first = HmmAlloc(128);
    void *neighbor = HmmAlloc(512);
    unsigned char *guard = HmmAlloc(64);

    assert(first && neighbor && guard);

    memset(first, 0xAB, 128);
    memset(guard, 0xCD, 64);

    HmmFree(neighbor);

    assert(validateHeap());

    void *beforeGrowth = sbrk(0);

    unsigned char *resized = hmmReAlloc(first, 400);

    assert(resized == first);
    assert(sbrk(0) == beforeGrowth);
    assert(hmmSize(resized) >= 400);

    verifyData(resized, 128, 0xAB);
    verifyData(guard, 64, 0xCD);

    memset(resized, 0xEF, 400);

    assert(validateHeap());

    /* Verify that the split remainder remains reusable. */
    void *reused = HmmAlloc(64);

    assert(reused != NULL);
    assert(validateHeap());

    verifyData(resized, 400, 0xEF);

    HmmFree(reused);
    HmmFree(resized);
    HmmFree(guard);

    assert(validateHeap());
    assert(sbrk(0) == initialBreak);
}

static void testCompleteNeighborAbsorption(void)
{
    void *initialBreak = sbrk(0);

    unsigned char *first = HmmAlloc(128);
    void *neighbor = HmmAlloc(256);
    void *guard = HmmAlloc(64);

    assert(first && neighbor && guard);

    memset(first, 0xBC, 128);

    block *current = payloadToBlock(first);
    block *next = payloadToBlock(neighbor);

    size_t maximumSize = getUserCapacity(current) + HEADER_SIZE + getBlockSize(next);

    HmmFree(neighbor);

    size_t previousCount = getBlockIndexCount();

    unsigned char *resized = hmmReAlloc(first, maximumSize);

    assert(resized == first);

    assert(getBlockIndexCount() == previousCount - 1);

    verifyData(resized, 128, 0xBC);

    memset(resized, 0xAB, maximumSize);

    assert(validateHeap());

    HmmFree(resized);
    HmmFree(guard);

    assert(validateHeap());
    assert(sbrk(0) == initialBreak);
}

static void testFallbackGrowth(void)
{
    void *initialBreak = sbrk(0);

    unsigned char *first = HmmAlloc(64);
    void *neighbor = HmmAlloc(64);
    unsigned char *guard = HmmAlloc(64);

    assert(first && neighbor && guard);

    memset(first, 0x12, 64);
    memset(guard, 0x34, 64);

    HmmFree(neighbor);

    uintptr_t oldAddress = (uintptr_t)first;

    unsigned char *resized = hmmReAlloc(first, 8192);

    assert(resized != NULL);
    assert((uintptr_t)resized != oldAddress);

    verifyData(resized, 64, 0x12);
    verifyData(guard, 64, 0x34);

    assert(validateHeap());

    HmmFree(resized);
    HmmFree(guard);

    assert(validateHeap());
    assert(sbrk(0) == initialBreak);
}

static void testFailedGrowth(void)
{
    void *initialBreak = sbrk(0);

    unsigned char *ptr = HmmAlloc(128);

    assert(ptr != NULL);

    memset(ptr, 0xAB, 128);

    size_t oldSize = hmmSize(ptr);
    size_t oldCount = getBlockIndexCount();
    void *oldBreak = sbrk(0);

    assert(hmmReAlloc(ptr, SIZE_MAX) == NULL);

    assert(hmmSize(ptr) == oldSize);
    assert(getBlockIndexCount() == oldCount);
    assert(sbrk(0) == oldBreak);

    verifyData(ptr, 128, 0xAB);

    assert(validateHeap());

    HmmFree(ptr);

    assert(validateHeap());
    assert(sbrk(0) == initialBreak);
}

int main(void)
{
    testInPlaceGrowth();
    testCompleteNeighborAbsorption();
    testFallbackGrowth();
    testFailedGrowth();

    assert(getBlockIndexCapacity() == 0);

    puts("In-place realloc growth: PASS");
    puts("Original pointer preservation: PASS");
    puts("Growth without extending heap: PASS");
    puts("Split remainder reuse: PASS");
    puts("Complete neighbor absorption: PASS");
    puts("Bitmap consistency: PASS");
    puts("Fallback realloc: PASS");
    puts("Failed realloc preserves original block: PASS");
    puts("Live data integrity: PASS");
    puts("Complete heap release: PASS");

    printf("Header size: %zu bytes\n", (size_t)HEADER_SIZE);

    return 0;
}
