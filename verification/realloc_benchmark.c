#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "Hmm.h"
#include "hmmInternal.h"

#define ITERATIONS 2000

typedef enum { ADJACENT_GROWTH, TAIL_GROWTH, TAIL_SHRINK } Scenario;

typedef struct {
    uint64_t elapsedNs;
    size_t preservedPointers;
    int64_t breakChange;
} BenchmarkResult;

static uint64_t monotonicTimeNs(void)
{
    struct timespec time;

    assert(clock_gettime(CLOCK_MONOTONIC, &time) == 0);

    return (uint64_t)time.tv_sec * UINT64_C(1000000000) + (uint64_t)time.tv_nsec;
}

static void verifyData(const unsigned char *ptr, size_t size, unsigned char pattern)
{
    for (size_t index = 0; index < size; index++) {
        assert(ptr[index] == pattern);
    }
}

static BenchmarkResult runBenchmark(Scenario scenario)
{
    BenchmarkResult result = {0};

    for (size_t iteration = 0; iteration < ITERATIONS; iteration++) {

        void *initialBreak = sbrk(0);

        size_t oldSize;
        size_t newSize;

        if (scenario == ADJACENT_GROWTH) {
            oldSize = 1024;
            newSize = 3072;
        } else if (scenario == TAIL_GROWTH) {
            oldSize = HEAP_CHUNK_SIZE - HEADER_SIZE;
            newSize = 32768;
        } else {
            oldSize = 32768;
            newSize = 128;
        }

        unsigned char *ptr = HmmAlloc(oldSize);

        assert(ptr != NULL);

        memset(ptr, 0xAB, oldSize);

        unsigned char *guard = NULL;

        if (scenario == ADJACENT_GROWTH) {
            void *neighbor = HmmAlloc(4096);

            guard = HmmAlloc(64);

            assert(neighbor != NULL);
            assert(guard != NULL);

            memset(guard, 0xCD, 64);

            HmmFree(neighbor);
        }

        uintptr_t oldAddress = (uintptr_t)ptr;
        uintptr_t beforeBreak = (uintptr_t)sbrk(0);

        uint64_t start = monotonicTimeNs();

        unsigned char *resized = hmmReAlloc(ptr, newSize);

        uint64_t end = monotonicTimeNs();

        uintptr_t afterBreak = (uintptr_t)sbrk(0);

        assert(resized != NULL);

        result.elapsedNs += end - start;

        result.breakChange += (int64_t)afterBreak - (int64_t)beforeBreak;

        if ((uintptr_t)resized == oldAddress) {
            result.preservedPointers++;
        }

        size_t preservedSize = oldSize < newSize ? oldSize : newSize;

        verifyData(resized, preservedSize, 0xAB);

        assert(hmmSize(resized) >= newSize);

        memset(resized, 0xEF, newSize);

        if (guard != NULL) {
            verifyData(guard, 64, 0xCD);
        }

        assert(validateHeap());

        HmmFree(resized);
        HmmFree(guard);

        assert(validateHeap());
        assert(sbrk(0) == initialBreak);
        assert(getBlockIndexCapacity() == 0);
    }

    return result;
}

static void printResult(const char *name, BenchmarkResult result)
{
    printf("%s,%.3f,%.2f,%.0f\n", name, (double)result.elapsedNs / ITERATIONS,
           100.0 * result.preservedPointers / ITERATIONS, (double)result.breakChange / ITERATIONS);
}

int main(void)
{
    BenchmarkResult adjacent = runBenchmark(ADJACENT_GROWTH);

    BenchmarkResult tailGrowth = runBenchmark(TAIL_GROWTH);

    BenchmarkResult tailShrink = runBenchmark(TAIL_SHRINK);

    puts("Scenario,Mean_ns,Pointer_preserved_pct,Break_delta_bytes");

    printResult("Adjacent growth", adjacent);
    printResult("Tail growth", tailGrowth);
    printResult("Tail shrinking", tailShrink);

    return 0;
}
