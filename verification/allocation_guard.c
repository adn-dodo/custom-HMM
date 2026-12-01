#define _DEFAULT_SOURCE

#include <assert.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include "Hmm.h"
#include "hmmInternal.h"

#if !HMM_ENABLE_CANARIES
#error "This test requires canary protection"
#endif

typedef enum { OVERFLOW_FREE, OVERFLOW_REALLOC, OVERFLOW_SIZE, CORRUPTED_REQUEST_SIZE } TestCase;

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

static void expectAbort(TestCase scenario)
{
    pid_t child = fork();

    assert(child >= 0);

    if (child == 0) {
        corruptAllocation(scenario);
        _exit(1);
    }

    int status;

    assert(waitpid(child, &status, 0) == child);
    assert(WIFSIGNALED(status));
    assert(WTERMSIG(status) == SIGABRT);
}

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

    expectAbort(OVERFLOW_FREE);
    expectAbort(OVERFLOW_REALLOC);
    expectAbort(OVERFLOW_SIZE);
    expectAbort(CORRUPTED_REQUEST_SIZE);

    testNormalOperations();
    testRealloc();
    testCalloc();
    testDiagnosticGuardValidation();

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
