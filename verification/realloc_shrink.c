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

int main(void)
{
    testShrinkAndReuse();
    testShrinkWithFreeNeighbor();
    testSmallRemainder();
    testTailReclamation();

    assert(getBlockIndexCapacity() == 0);

    puts("In-place realloc shrinking: PASS");
    puts("Original pointer preservation: PASS");
    puts("Unused capacity reclamation: PASS");
    puts("Split remainder reuse: PASS");
    puts("Adjacent free block coalescing: PASS");
    puts("Minimum block size preservation: PASS");
    puts("Trailing memory returned to OS: PASS");
    puts("Live data integrity: PASS");
    puts("Heap and bitmap integrity: PASS");
    puts("Complete heap release: PASS");

    return 0;
}
