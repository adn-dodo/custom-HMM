/* Recorded result: PASS in the isolated comment-audit run (make verify).
 * Re-run the test to determine the current result. */

#define _DEFAULT_SOURCE

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

#include "Hmm.h"
#include "hmmInternal.h"
#include "expect_abort.h"

#if !HMM_ENABLE_CANARIES
#error "This test requires canary protection"
#endif

typedef enum { OVERFLOW_FREE, OVERFLOW_REALLOC, OVERFLOW_SIZE, CORRUPTED_REQUEST_SIZE } TestCase;

/*
 * Purpose: Check that the guard detects requested-boundary corruption on different API
 * paths.
 * Logic: Allocate 13 bytes, flip the first canary byte and invoke free, realloc to 128 or
 * size; alternatively overwrite the stored request size with SIZE_MAX and free.
 * Expected result: The child must terminate with SIGABRT and the exact allocation-guard
 * diagnostic; ordinary failure or another abort does not pass.
 */
static void corruptAllocation(TestCase scenario)
{
    unsigned char *ptr = HmmAlloc(13);

    if (ptr == NULL) {
        _exit(2);
    }

    memset(ptr, 0xAB, 13);

    block *current = payloadToBlock(ptr);
    unsigned char *payload = blockToPayload(current);

    if (scenario == CORRUPTED_REQUEST_SIZE) {
        size_t invalidSize = SIZE_MAX;

        memcpy(payload + getBlockSize(current) - sizeof(size_t), &invalidSize, sizeof(invalidSize));

        HmmFree(ptr);
        return;
    }

    /* Deliberately corrupt the first byte of the canary. */
    payload[13] ^= 0xFF;

    switch (scenario) {
    case OVERFLOW_FREE:
        HmmFree(ptr);
        break;

    case OVERFLOW_REALLOC:
        (void)hmmReAlloc(ptr, 128);
        break;

    case OVERFLOW_SIZE:
        (void)hmmSize(ptr);
        break;

    default:
        _exit(2);
    }
}

static void runAbortScenario(int scenario)
{
    corruptAllocation((TestCase)scenario);
}

static void expectAbort(TestCase scenario)
{
    expectHeapAbort(runAbortScenario, scenario, "HMM: allocation guard corruption detected\n");
}

/*
 * Purpose: Ensure canaries do not interfere with valid allocation.
 * Logic: For sizes 1 through 128, allocate, check alignment and reported requested size,
 * fill/read all bytes and free.
 * Expected result: All valid data checks pass, the heap validates and the break is
 * restored.
 */
static void testNormalOperations(void)
{
    void *initialBreak = sbrk(0);

    for (size_t size = 1; size <= 128; size++) {
        unsigned char *ptr = HmmAlloc(size);

        assert(ptr != NULL);
        assert((uintptr_t)ptr % ALIGNMENT == 0);
        assert(hmmSize(ptr) == size);

        memset(ptr, 0xCD, size);

        for (size_t index = 0; index < size; index++) {
            assert(ptr[index] == 0xCD);
        }

        HmmFree(ptr);
        assert(validateHeap());
    }

    assert(sbrk(0) == initialBreak);
}

/*
 * Purpose: Check that realloc updates canaries without losing live data.
 * Logic: Resize 20 bytes to 10, 24 and 1024; request SIZE_MAX, then resize to zero.
 * Expected result: The first two resizes preserve the address, retained bytes and reported
 * sizes are correct, failed growth preserves the allocation and zero-size frees it.
 */
static void testRealloc(void)
{
    unsigned char *ptr = HmmAlloc(20);

    assert(ptr != NULL);

    memset(ptr, 0xAB, 20);

    unsigned char *shrunk = hmmReAlloc(ptr, 10);

    assert(shrunk == ptr);
    assert(hmmSize(shrunk) == 10);

    for (size_t index = 0; index < 10; index++) {
        assert(shrunk[index] == 0xAB);
    }

    unsigned char *expanded = hmmReAlloc(shrunk, 24);

    assert(expanded == shrunk);
    assert(hmmSize(expanded) == 24);

    unsigned char *grown = hmmReAlloc(expanded, 1024);

    assert(grown != NULL);
    assert(hmmSize(grown) == 1024);

    for (size_t index = 0; index < 10; index++) {
        assert(grown[index] == 0xAB);
    }

    assert(hmmReAlloc(grown, SIZE_MAX) == NULL);

    assert(hmmSize(grown) == 1024);
    assert(grown[0] == 0xAB);

    assert(hmmReAlloc(grown, 0) == NULL);
    assert(validateHeap());
}

/*
 * Purpose: Check interaction between zeroing and allocation guards.
 * Logic: Request calloc(13, 3), check size and all 39 bytes, then free.
 * Expected result: Size is 39, all bytes are zero and heap validation succeeds.
 */
static void testCalloc(void)
{
    unsigned char *ptr = hmmCalloc(13, 3);

    assert(ptr != NULL);
    assert(hmmSize(ptr) == 39);

    for (size_t index = 0; index < 39; index++) {
        assert(ptr[index] == 0);
    }

    HmmFree(ptr);

    assert(validateHeap());
}

/*
 * Purpose: Verify nonfatal diagnostic detection as well as normal recovery.
 * Logic: Allocate 13 bytes, flip the first canary byte, check the guard and heap, then flip
 * it back.
 * Expected result: Both validators reject the altered canary and accept it after
 * restoration.
 */
static void testDiagnosticGuardValidation(void)
{
    void *ptr = HmmAlloc(13);

    assert(ptr != NULL);
    assert(validateHeap());

    block *current = payloadToBlock(ptr);
    unsigned char *payload = blockToPayload(current);

    payload[13] ^= 0xFF;

    assert(!hasValidAllocationGuard(current));
    assert(!validateHeap());

    payload[13] ^= 0xFF;

    assert(hasValidAllocationGuard(current));
    assert(validateHeap());

    HmmFree(ptr);

    assert(validateHeap());
}

int main(void)
{
    struct rlimit limit = {0, 0};

    assert(setrlimit(RLIMIT_CORE, &limit) == 0);

    /* Each child must report the allocation-guard error, not a setup abort. */
    expectAbort(OVERFLOW_FREE);
    expectAbort(OVERFLOW_REALLOC);
    expectAbort(OVERFLOW_SIZE);
    expectAbort(CORRUPTED_REQUEST_SIZE);

    testNormalOperations();
    testRealloc();
    testCalloc();
    testDiagnosticGuardValidation();

    /* Guard overhead must not wrap an oversized request into a small block. */
    assert(HmmAlloc(SIZE_MAX) == NULL);
    assert(validateHeap());

    assert(getBlockIndexCapacity() == 0);

    puts("One-byte overflow during free: PASS");
    puts("Overflow detection during realloc: PASS");
    puts("Overflow detection during size query: PASS");
    puts("Corrupted requested size: PASS");
    puts("Normal allocations and alignment: PASS");
    puts("Realloc shrink and growth: PASS");
    puts("Failed realloc preserves old allocation: PASS");
    puts("Calloc with canaries: PASS");
    puts("Diagnostic canary validation: PASS");
    puts("Allocation size overflow: PASS");
    puts("Complete heap release: PASS");

    printf("Header size: %zu bytes\n", (size_t)HEADER_SIZE);

    return 0;
}
