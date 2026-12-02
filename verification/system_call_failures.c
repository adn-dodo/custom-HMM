#define _DEFAULT_SOURCE

#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <unistd.h>

#include "Hmm.h"
#include "hmmInternal.h"

static bool failPositiveSbrk;
static bool failNegativeSbrk;
static bool failMmap;

static size_t injectedFailures;

void *__real_sbrk(intptr_t increment);

void *__real_mmap(void *address, size_t length, int protection, int flags, int fd, off_t offset);

void *__wrap_sbrk(intptr_t increment)
{
    if ((increment > 0 && failPositiveSbrk) || (increment < 0 && failNegativeSbrk)) {

        injectedFailures++;
        errno = ENOMEM;

        return (void *)-1;
    }

    return __real_sbrk(increment);
}

void *__wrap_mmap(void *address, size_t length, int protection, int flags, int fd, off_t offset)
{
    if (failMmap) {
        injectedFailures++;
        errno = ENOMEM;

        return MAP_FAILED;
    }

    return __real_mmap(address, length, protection, flags, fd, offset);
}

static void verifyData(const unsigned char *ptr, size_t size)
{
    for (size_t index = 0; index < size; index++) {
        assert(ptr[index] == 0xAB);
    }
}

static void verifyEmptyHeap(void *initialBreak)
{
    assert(validateHeap());
    assert(sbrk(0) == initialBreak);
    assert(getBlockIndexCount() == 0);
    assert(getBlockIndexCapacity() == 0);
}

static void testInitialMmapFailure(void)
{
    void *initialBreak = sbrk(0);

    size_t previousFailures = injectedFailures;

    failMmap = true;

    assert(HmmAlloc(128) == NULL);

    failMmap = false;

    assert(injectedFailures > previousFailures);

    verifyEmptyHeap(initialBreak);

    void *ptr = HmmAlloc(128);

    assert(ptr != NULL);

    HmmFree(ptr);

    verifyEmptyHeap(initialBreak);
}

static void testInitialSbrkFailure(void)
{
    void *initialBreak = sbrk(0);

    size_t previousFailures = injectedFailures;

    failPositiveSbrk = true;

    assert(HmmAlloc(128) == NULL);

    failPositiveSbrk = false;

    assert(injectedFailures > previousFailures);

    verifyEmptyHeap(initialBreak);

    void *ptr = HmmAlloc(128);

    assert(ptr != NULL);

    HmmFree(ptr);

    verifyEmptyHeap(initialBreak);
}

static void testBitmapExpansionFailure(void)
{
    void *initialBreak = sbrk(0);

    unsigned char *ptr = HmmAlloc(128);

    assert(ptr != NULL);

    memset(ptr, 0xAB, 128);

    void *oldBreak = sbrk(0);
    size_t oldCapacity = getBlockIndexCapacity();
    size_t oldCount = getBlockIndexCount();

    size_t previousFailures = injectedFailures;

    failMmap = true;

    assert(HmmAlloc(1024 * 1024) == NULL);

    failMmap = false;

    assert(injectedFailures > previousFailures);

    assert(sbrk(0) == oldBreak);
    assert(getBlockIndexCapacity() == oldCapacity);
    assert(getBlockIndexCount() == oldCount);

    verifyData(ptr, 128);

    assert(validateHeap());

    void *large = HmmAlloc(1024 * 1024);

    assert(large != NULL);

    verifyData(ptr, 128);

    HmmFree(large);
    HmmFree(ptr);

    verifyEmptyHeap(initialBreak);
}

static void testAllocationGrowthFailure(void)
{
    void *initialBreak = sbrk(0);

    unsigned char *ptr = HmmAlloc(128);

    assert(ptr != NULL);

    memset(ptr, 0xAB, 128);

    void *oldBreak = sbrk(0);
    size_t oldCount = getBlockIndexCount();

    size_t previousFailures = injectedFailures;

    failPositiveSbrk = true;

    assert(HmmAlloc(16384) == NULL);

    failPositiveSbrk = false;

    assert(injectedFailures > previousFailures);

    assert(sbrk(0) == oldBreak);
    assert(getBlockIndexCount() == oldCount);

    verifyData(ptr, 128);

    assert(validateHeap());

    void *large = HmmAlloc(16384);

    assert(large != NULL);

    HmmFree(large);
    HmmFree(ptr);

    verifyEmptyHeap(initialBreak);
}

static void testReallocGrowthFailure(bool directTail)
{
    void *initialBreak = sbrk(0);

    size_t guardOverhead = getGuardedAllocationSize(1) - 1;

    size_t requested = directTail ? HEAP_CHUNK_SIZE - HEADER_SIZE - guardOverhead : 128;

    unsigned char *ptr = HmmAlloc(requested);

    assert(ptr != NULL);

    memset(ptr, 0xAB, requested);

    void *oldBreak = sbrk(0);
    size_t oldSize = hmmSize(ptr);
    size_t oldCount = getBlockIndexCount();

    size_t previousFailures = injectedFailures;

    failPositiveSbrk = true;

    assert(hmmReAlloc(ptr, 16384) == NULL);

    failPositiveSbrk = false;

    assert(injectedFailures > previousFailures);

    assert(sbrk(0) == oldBreak);
    assert(hmmSize(ptr) == oldSize);
    assert(getBlockIndexCount() == oldCount);

    verifyData(ptr, requested);

    assert(validateHeap());

    unsigned char *resized = hmmReAlloc(ptr, 16384);

    assert(resized == ptr);

    verifyData(resized, requested);

    HmmFree(resized);

    verifyEmptyHeap(initialBreak);
}

static void testCompleteTrimFailure(void)
{
    void *initialBreak = sbrk(0);

    void *ptr = HmmAlloc(16384);

    assert(ptr != NULL);

    void *oldBreak = sbrk(0);

    size_t previousFailures = injectedFailures;

    failNegativeSbrk = true;

    HmmFree(ptr);

    failNegativeSbrk = false;

    assert(injectedFailures > previousFailures);

    assert(sbrk(0) == oldBreak);
    assert(getBlockIndexCount() == 1);

    assert(validateHeap());

    void *reused = HmmAlloc(16384);

    assert(reused != NULL);
    assert(sbrk(0) == oldBreak);

    HmmFree(reused);

    verifyEmptyHeap(initialBreak);
}

static void testTrailingTrimFailure(bool exactTrim)
{
    void *initialBreak = sbrk(0);

    size_t guardOverhead = getGuardedAllocationSize(1) - 1;

    size_t anchorSize = exactTrim ? HEAP_CHUNK_SIZE - HEADER_SIZE - guardOverhead : 128;

    size_t victimSize = exactTrim ? 2 * HEAP_CHUNK_SIZE - HEADER_SIZE - guardOverhead : 32768;

    unsigned char *anchor = HmmAlloc(anchorSize);

    void *victim = HmmAlloc(victimSize);

    assert(anchor != NULL);
    assert(victim != NULL);

    memset(anchor, 0xAB, anchorSize);

    void *oldBreak = sbrk(0);

    size_t previousFailures = injectedFailures;

    failNegativeSbrk = true;

    HmmFree(victim);

    failNegativeSbrk = false;

    assert(injectedFailures > previousFailures);

    assert(sbrk(0) == oldBreak);

    verifyData(anchor, anchorSize);

    assert(validateHeap());

    void *reused = HmmAlloc(victimSize);

    assert(reused != NULL);
    assert(sbrk(0) == oldBreak);

    HmmFree(reused);

    assert((uintptr_t)sbrk(0) < (uintptr_t)oldBreak);

    verifyData(anchor, anchorSize);

    assert(validateHeap());

    HmmFree(anchor);

    verifyEmptyHeap(initialBreak);
}

int main(void)
{
    testInitialMmapFailure();
    testInitialSbrkFailure();
    testBitmapExpansionFailure();
    testAllocationGrowthFailure();

    testReallocGrowthFailure(true);
    testReallocGrowthFailure(false);

    testCompleteTrimFailure();

    testTrailingTrimFailure(true);
    testTrailingTrimFailure(false);

    puts("Initial mmap failure: PASS");
    puts("Initial sbrk failure: PASS");
    puts("Bitmap expansion failure: PASS");
    puts("Allocation growth failure: PASS");
    puts("Direct-tail realloc failure: PASS");
    puts("Free-neighbor realloc failure: PASS");
    puts("Complete heap trim failure: PASS");
    puts("Exact trailing trim failure: PASS");
    puts("Partial trailing trim failure: PASS");
    puts("Recovery after failures: PASS");
    puts("Heap and bitmap integrity: PASS");
    puts("Complete heap release: PASS");

    printf("Injected failures: %zu\n", injectedFailures);

    return 0;
}
