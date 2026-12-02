#define _DEFAULT_SOURCE

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "Hmm.h"
#include "hmmInternal.h"

typedef struct {
    size_t freeBytes;
    size_t largestFree;
    size_t freeBlocks;
    size_t heapBytes;
    size_t indexBytes;
    double fragmentation;
} HeapMetrics;

typedef struct {
    HeapMetrics before;
    HeapMetrics afterSmall;
    HeapMetrics afterLarge;

    size_t selectedBlockSize;
    size_t additionalGrowth;
} ExperimentResult;

static HeapMetrics measureHeap(block *first)
{
    HeapMetrics metrics = {0};

    assert(validateHeap());

    for (block *current = first; current != NULL; current = getNextPhysicalBlock(current)) {

        if (!isBlockFree(current)) {
            continue;
        }

        size_t size = getBlockSize(current);

        metrics.freeBytes += size;
        metrics.freeBlocks++;

        if (size > metrics.largestFree) {
            metrics.largestFree = size;
        }
    }

    metrics.heapBytes =
        (uintptr_t)heapState.programBreak - (uintptr_t)heapState.initialProgramBreak;

    metrics.indexBytes = getBlockIndexCapacity();

    if (metrics.freeBytes != 0) {
        metrics.fragmentation = 100.0 * (1.0 - (double)metrics.largestFree / metrics.freeBytes);
    }

    return metrics;
}

static void verifyData(const unsigned char *ptr, size_t size, unsigned char pattern)
{
    for (size_t index = 0; index < size; index++) {
        assert(ptr[index] == pattern);
    }
}

static ExperimentResult runExperiment(bool largeFirst)
{
    ExperimentResult result = {0};

    void *initialBreak = sbrk(0);

    unsigned char *anchor = HmmAlloc(64);

    void *small = HmmAlloc(512);
    unsigned char *guard1 = HmmAlloc(64);

    void *medium = HmmAlloc(1024);
    unsigned char *guard2 = HmmAlloc(64);

    void *large = HmmAlloc(4096);
    unsigned char *guard3 = HmmAlloc(64);

    assert(anchor && small && medium && large);
    assert(guard1 && guard2 && guard3);

    memset(anchor, 0x11, 64);
    memset(guard1, 0x22, 64);
    memset(guard2, 0x33, 64);
    memset(guard3, 0x44, 64);

    uintptr_t smallAddress = (uintptr_t)small;
    uintptr_t mediumAddress = (uintptr_t)medium;
    uintptr_t largeAddress = (uintptr_t)large;

    if (largeFirst) {
        HmmFree(small);
        HmmFree(medium);
        HmmFree(large);
    } else {
        HmmFree(large);
        HmmFree(medium);
        HmmFree(small);
    }

    block *first = payloadToBlock(anchor);

    result.before = measureHeap(first);

    void *firstRequest = HmmAlloc(480);

    assert(firstRequest != NULL);

    uintptr_t selected = (uintptr_t)firstRequest;

    if (selected == smallAddress) {
        result.selectedBlockSize = 512;
    } else if (selected == mediumAddress) {
        result.selectedBlockSize = 1024;
    } else if (selected == largeAddress) {
        result.selectedBlockSize = 4096;
    }

    memset(firstRequest, 0xAB, 480);

    result.afterSmall = measureHeap(first);

    uintptr_t beforeGrowth = (uintptr_t)sbrk(0);

    void *secondRequest = HmmAlloc(4000);

    assert(secondRequest != NULL);

    uintptr_t afterGrowth = (uintptr_t)sbrk(0);

    result.additionalGrowth = afterGrowth - beforeGrowth;

    memset(secondRequest, 0xCD, 4000);

    result.afterLarge = measureHeap(first);

    verifyData(firstRequest, 480, 0xAB);
    verifyData(secondRequest, 4000, 0xCD);

    verifyData(anchor, 64, 0x11);
    verifyData(guard1, 64, 0x22);
    verifyData(guard2, 64, 0x33);
    verifyData(guard3, 64, 0x44);

    HmmFree(firstRequest);
    HmmFree(secondRequest);

    HmmFree(guard1);
    HmmFree(guard2);
    HmmFree(guard3);
    HmmFree(anchor);

    assert(validateHeap());
    assert(sbrk(0) == initialBreak);
    assert(getBlockIndexCapacity() == 0);

    return result;
}

static void printMetrics(const char *stage, HeapMetrics metrics)
{
    printf("%-22s %10zu %10zu %8zu %12.2f%% %10zu %10zu\n", stage, metrics.freeBytes,
           metrics.largestFree, metrics.freeBlocks, metrics.fragmentation, metrics.heapBytes,
           metrics.indexBytes);
}

static void printExperiment(const char *name, ExperimentResult result)
{
    printf("\n========== %s ==========\n", name);

    printf("%-22s %10s %10s %8s %13s %10s %10s\n", "Stage", "Free bytes", "Largest", "Blocks",
           "Fragmentation", "Heap", "Index");

    printMetrics("Before requests", result.before);
    printMetrics("After 480 bytes", result.afterSmall);
    printMetrics("After 4000 bytes", result.afterLarge);

    printf("\nSelected free block: %zu bytes\n", result.selectedBlockSize);

    printf("Additional heap growth: %zu bytes\n", result.additionalGrowth);
}

int main(void)
{
    ExperimentResult largeFirst = runExperiment(true);
    ExperimentResult smallFirst = runExperiment(false);

    printExperiment("Large block first", largeFirst);
    printExperiment("Small block first", smallFirst);

    puts("\nData integrity: PASS");
    puts("Heap integrity: PASS");
    puts("Complete heap release: PASS");

    return 0;
}
