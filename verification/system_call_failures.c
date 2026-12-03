#define _DEFAULT_SOURCE

#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/types.h>
#include <unistd.h>

#include "Hmm.h"
#include "hmmInternal.h"
#include "expect_abort.h"

static bool failPositiveSbrk;
static bool failNegativeSbrk;
static bool failMmap;
static bool failNextMunmap;
static size_t successfulUnmaps;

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

int __real_munmap(void *address, size_t length);

int __wrap_munmap(void *address, size_t length)
{
    if (failNextMunmap) {
        failNextMunmap = false;
        injectedFailures++;
        errno = ENOMEM;
        return -1;
    }

    int result = __real_munmap(address, length);
    if (result == 0) {
        successfulUnmaps++;
    }
    return result;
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

static void testBitmapReplacementFailure(void)
{
    void *initialBreak = sbrk(0);
    unsigned char *ptr = HmmAlloc(128);
    assert(ptr != NULL);
    memset(ptr, 0xAB, 128);

    void *oldBreak = sbrk(0);
    size_t oldCapacity = getBlockIndexCapacity();
    size_t oldCount = getBlockIndexCount();
    size_t previousFailures = injectedFailures;
    size_t previousUnmaps = successfulUnmaps;

    failNextMunmap = true;
    assert(HmmAlloc(1024 * 1024) == NULL);

    assert(!failNextMunmap);
    assert(injectedFailures == previousFailures + 1);
    assert(successfulUnmaps == previousUnmaps + 1);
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

static void runBitmapCleanupFailure(int scenario)
{
    if (scenario == 0) {
        /* Initial heap growth fails after the bitmap was mapped. */
        failPositiveSbrk = true;
        failNextMunmap = true;
        (void)HmmAlloc(128);
    } else {
        /* Heap trimming succeeded, but bitmap release fails. */
        void *ptr = HmmAlloc(128);
        assert(ptr != NULL);
        failNextMunmap = true;
        HmmFree(ptr);
    }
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
    struct rlimit limit = {0, 0};
    assert(setrlimit(RLIMIT_CORE, &limit) == 0);

    testInitialMmapFailure();
    testInitialSbrkFailure();
    testBitmapExpansionFailure();
    testBitmapReplacementFailure();
    testAllocationGrowthFailure();

    testReallocGrowthFailure(true);
    testReallocGrowthFailure(false);

    testCompleteTrimFailure();

    testTrailingTrimFailure(true);
    testTrailingTrimFailure(false);

    expectHeapAbort(runBitmapCleanupFailure, 0,
                    "HMM: block index inconsistency detected\n");
    expectHeapAbort(runBitmapCleanupFailure, 1,
                    "HMM: block index inconsistency detected\n");

    puts("Bitmap replacement munmap failure: PASS");
    puts("Initial growth rollback munmap failure: PASS");
    puts("Final trim munmap failure: PASS");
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

    printf("Injected failures in parent: %zu\n", injectedFailures);

    return 0;
}
