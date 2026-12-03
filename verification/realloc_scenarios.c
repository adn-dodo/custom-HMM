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

    /* Verify reuse of this exact remainder, not another free block. */
    block *remainder = getNextPhysicalBlock(payloadToBlock(resized));
    assert(remainder != NULL && isBlockFree(remainder));
    void *expected = blockToPayload(remainder);

    void *reused = HmmAlloc(64);
    assert(reused == expected);
    assert(sbrk(0) == beforeGrowth);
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

static void testShrinkAndReuse(void)
{
    void *initialBreak = sbrk(0);

    unsigned char *ptr = HmmAlloc(1024);
    unsigned char *guard = HmmAlloc(64);

    assert(ptr && guard);

    memset(ptr, 0xAB, 1024);
    memset(guard, 0xCD, 64);

    block *current = payloadToBlock(ptr);
    size_t oldCapacity = getBlockSize(current);

    unsigned char *shrunk = hmmReAlloc(ptr, 128);

    assert(shrunk == ptr);
    assert(getBlockSize(current) < oldCapacity);
    assert(hmmSize(shrunk) >= 128);

    verifyData(shrunk, 128, 0xAB);
    verifyData(guard, 64, 0xCD);

    block *remainder = getNextPhysicalBlock(current);

    assert(remainder != NULL);
    assert(isBlockFree(remainder));
    assert(validateHeap());

    void *expected = blockToPayload(remainder);
    void *beforeReuse = sbrk(0);

    void *reused = HmmAlloc(256);

    assert(reused == expected);
    assert(sbrk(0) == beforeReuse);

    memset(reused, 0xEF, 256);

    verifyData(shrunk, 128, 0xAB);
    verifyData(guard, 64, 0xCD);

    HmmFree(reused);
    HmmFree(shrunk);
    HmmFree(guard);

    assert(validateHeap());
    assert(sbrk(0) == initialBreak);
}

static void testShrinkWithFreeNeighbor(void)
{
    void *initialBreak = sbrk(0);

    unsigned char *ptr = HmmAlloc(1024);
    void *neighbor = HmmAlloc(512);
    unsigned char *guard = HmmAlloc(64);

    assert(ptr && neighbor && guard);

    memset(ptr, 0xAB, 1024);
    memset(guard, 0xCD, 64);

    HmmFree(neighbor);

    block *current = payloadToBlock(ptr);
    size_t oldSize = getBlockSize(current);

    block *next = getNextPhysicalBlock(current);

    assert(next != NULL);
    assert(isBlockFree(next));

    size_t combinedSize = oldSize + HEADER_SIZE + getBlockSize(next);

    assert(hmmReAlloc(ptr, 128) == ptr);

    block *remainder = getNextPhysicalBlock(current);

    assert(remainder != NULL);
    assert(isBlockFree(remainder));

    assert(getBlockSize(current) + HEADER_SIZE + getBlockSize(remainder) == combinedSize);

    assert(getNextPhysicalBlock(remainder) == payloadToBlock(guard));

    verifyData(ptr, 128, 0xAB);
    verifyData(guard, 64, 0xCD);

    assert(validateHeap());

    HmmFree(ptr);
    HmmFree(guard);

    assert(validateHeap());
    assert(sbrk(0) == initialBreak);
}

static void testSmallRemainder(void)
{
    void *initialBreak = sbrk(0);

    unsigned char *ptr = HmmAlloc(64);

    assert(ptr != NULL);

    memset(ptr, 0xAB, 64);

    block *current = payloadToBlock(ptr);

    size_t oldCapacity = getBlockSize(current);
    size_t oldCount = getBlockIndexCount();

    assert(hmmReAlloc(ptr, 63) == ptr);

    assert(getBlockSize(current) == oldCapacity);
    assert(getBlockIndexCount() == oldCount);

    verifyData(ptr, 63, 0xAB);

    assert(validateHeap());

    HmmFree(ptr);

    assert(validateHeap());
    assert(sbrk(0) == initialBreak);
}

static void testTailReclamation(void)
{
    void *initialBreak = sbrk(0);

    unsigned char *ptr = HmmAlloc(32768);

    assert(ptr != NULL);

    memset(ptr, 0xEF, 32768);

    uintptr_t beforeShrink = (uintptr_t)sbrk(0);

    assert(hmmReAlloc(ptr, 128) == ptr);

    uintptr_t afterShrink = (uintptr_t)sbrk(0);

    assert(afterShrink < beforeShrink);

    verifyData(ptr, 128, 0xEF);

    assert(validateHeap());

    HmmFree(ptr);

    assert(validateHeap());
    assert(sbrk(0) == initialBreak);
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
    testInPlaceGrowth();
    puts("testInPlaceGrowth: PASS");

    testCompleteNeighborAbsorption();
    puts("testCompleteNeighborAbsorption: PASS");

    testFallbackGrowth();
    puts("testFallbackGrowth: PASS");

    testFailedGrowth();
    puts("testFailedGrowth: PASS");

    testShrinkAndReuse();
    puts("testShrinkAndReuse: PASS");

    testShrinkWithFreeNeighbor();
    puts("testShrinkWithFreeNeighbor: PASS");

    testSmallRemainder();
    puts("testSmallRemainder: PASS");

    testTailReclamation();
    puts("testTailReclamation: PASS");

    testDirectTailExpansion();
    puts("testDirectTailExpansion: PASS");

    testTrailingFreeNeighbor();
    puts("testTrailingFreeNeighbor: PASS");

    testRejectedTailExpansion();
    puts("testRejectedTailExpansion: PASS");

    assert(getBlockIndexCapacity() == 0);
    puts("All realloc scenarios passed");
    return 0;
}
