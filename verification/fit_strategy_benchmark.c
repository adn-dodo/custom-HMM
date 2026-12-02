#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "Hmm.h"
#include "hmmInternal.h"

#define SLOT_COUNT 128
#define OPERATIONS 16384
#define SAMPLE_INTERVAL 128

typedef enum { SMALL_OBJECTS, MIXED_OBJECTS, BIMODAL_OBJECTS } Workload;

typedef struct {
    unsigned char *ptr;
    size_t requested;
    unsigned char pattern;
} Allocation;

typedef struct {
    uint64_t allocationNs;
    uint64_t freeNs;

    size_t allocations;
    size_t frees;

    size_t peakHeap;
    size_t peakIndex;
    size_t growthEvents;

    uint64_t sampledRequested;
    uint64_t sampledCapacity;

    double fragmentationSum;
    size_t samples;
} BenchmarkResult;

static uint32_t nextRandom(uint32_t *state)
{
    uint32_t value = *state;

    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;

    *state = value;

    return value;
}

static uint64_t monotonicTimeNs(void)
{
    struct timespec time;

    assert(clock_gettime(CLOCK_MONOTONIC, &time) == 0);

    return (uint64_t)time.tv_sec * UINT64_C(1000000000) + (uint64_t)time.tv_nsec;
}

static size_t getHeapBytes(void)
{
    return (uintptr_t)heapState.programBreak - (uintptr_t)heapState.initialProgramBreak;
}

static size_t generateSize(Workload workload, uint32_t *state)
{
    uint32_t value = nextRandom(state);

    switch (workload) {
    case SMALL_OBJECTS:
        return 1 + value % 256;

    case MIXED_OBJECTS:
        if (value % 4 != 0) {
            return 1 + nextRandom(state) % 256;
        }

        return 257 + nextRandom(state) % 7936;

    case BIMODAL_OBJECTS:
        if (value % 2 == 0) {
            return 16 + nextRandom(state) % 113;
        }

        return 4096 + nextRandom(state) % 4097;
    }

    assert(0);

    return 0;
}

static void verifyAllocation(const Allocation *allocation)
{
    for (size_t index = 0; index < allocation->requested; index++) {

        assert(allocation->ptr[index] == allocation->pattern);
    }
}

static void collectMetrics(BenchmarkResult *result, const Allocation *slots)
{
    assert(validateHeap());

    size_t totalFree = 0;
    size_t largestFree = 0;

    for (block *current = heapState.freeListHead; current != NULL;
         current = getFreeLinks(current)->nextFree) {

        size_t size = getBlockSize(current);

        totalFree += size;

        if (size > largestFree) {
            largestFree = size;
        }
    }

    if (totalFree != 0) {
        result->fragmentationSum += 100.0 * (1.0 - (double)largestFree / totalFree);
    }

    result->samples++;

    for (size_t index = 0; index < SLOT_COUNT; index++) {

        if (slots[index].ptr != NULL) {
            size_t capacity = hmmSize(slots[index].ptr);

            assert(capacity >= slots[index].requested);

            result->sampledRequested += slots[index].requested;
            result->sampledCapacity += capacity;
        }
    }
}

static BenchmarkResult runBenchmark(Workload workload, uint32_t seed)
{
    Allocation slots[SLOT_COUNT] = {0};
    BenchmarkResult result = {0};

    void *initialBreak = sbrk(0);

    uint32_t randomState = seed;

    assert(validateHeap());

    for (size_t operation = 0; operation < OPERATIONS; operation++) {

        size_t index = nextRandom(&randomState) % SLOT_COUNT;

        Allocation *slot = &slots[index];

        size_t beforeHeap = getHeapBytes();

        if (slot->ptr == NULL) {
            size_t requested = generateSize(workload, &randomState);

            uint64_t start = monotonicTimeNs();

            unsigned char *ptr = HmmAlloc(requested);

            uint64_t end = monotonicTimeNs();

            assert(ptr != NULL);

            result.allocationNs += end - start;
            result.allocations++;

            slot->ptr = ptr;
            slot->requested = requested;
            slot->pattern = (unsigned char)(operation + index);

            assert((uintptr_t)ptr % ALIGNMENT == 0);

            memset(ptr, slot->pattern, requested);
        } else {
            verifyAllocation(slot);

            uint64_t start = monotonicTimeNs();

            HmmFree(slot->ptr);

            uint64_t end = monotonicTimeNs();

            result.freeNs += end - start;
            result.frees++;

            *slot = (Allocation){0};
        }

        size_t afterHeap = getHeapBytes();

        if (afterHeap > beforeHeap) {
            result.growthEvents++;
        }

        if (afterHeap > result.peakHeap) {
            result.peakHeap = afterHeap;
        }

        size_t indexBytes = getBlockIndexCapacity();

        if (indexBytes > result.peakIndex) {
            result.peakIndex = indexBytes;
        }

        if ((operation + 1) % SAMPLE_INTERVAL == 0) {
            collectMetrics(&result, slots);
        }
    }

    for (size_t index = 0; index < SLOT_COUNT; index++) {

        if (slots[index].ptr != NULL) {
            verifyAllocation(&slots[index]);

            HmmFree(slots[index].ptr);
        }
    }

    assert(validateHeap());
    assert(sbrk(0) == initialBreak);
    assert(getBlockIndexCapacity() == 0);

    return result;
}

static void printResult(const char *name, uint32_t seed, BenchmarkResult result)
{
    double internalFragmentation = 0.0;

    if (result.sampledCapacity != 0) {
        internalFragmentation =
            100.0 * (1.0 - (double)result.sampledRequested / result.sampledCapacity);
    }

    printf("%s,%u,%zu,%zu,%.2f,%.2f,%zu,%zu,%zu,%.2f,%.2f\n", name, seed, result.allocations,
           result.frees, (double)result.allocationNs / result.allocations,
           (double)result.freeNs / result.frees, result.peakHeap, result.peakIndex,
           result.growthEvents, result.fragmentationSum / result.samples, internalFragmentation);
}

int main(void)
{
    const uint32_t seeds[] = {12345, 67890, 314159};

    const char *names[] = {"Small", "Mixed", "Bimodal"};

    puts("Workload,Seed,Allocations,Frees,Alloc_ns,Free_ns,"
         "Peak_heap,Peak_index,Growth_events,"
         "External_pct,Internal_pct");

    for (size_t workload = 0; workload < 3; workload++) {
        for (size_t index = 0; index < sizeof(seeds) / sizeof(seeds[0]); index++) {

            BenchmarkResult result = runBenchmark((Workload)workload, seeds[index]);

            printResult(names[workload], seeds[index], result);
        }
    }

    return 0;
}
