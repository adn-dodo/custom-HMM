#define _DEFAULT_SOURCE

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "Hmm.h"

#define BLOCK_COUNT 1000

typedef struct {
    size_t requestSize;
    size_t requestedMemory;
    size_t heapGrowth;
    size_t growthCount;
} BenchmarkResult;

static BenchmarkResult benchmark(size_t size)
{
    unsigned char *blocks[BLOCK_COUNT];

    void *initialBreak = sbrk(0);
    assert(initialBreak != (void *)-1);

    void *previousBreak = initialBreak;
    size_t growthCount = 0;

    for (size_t index = 0; index < BLOCK_COUNT; index++) {
        blocks[index] = HmmAlloc(size);

        assert(blocks[index] != NULL);
        assert((uintptr_t)blocks[index] % _Alignof(max_align_t) == 0);

        memset(blocks[index], index % 251, size);

        void *currentBreak = sbrk(0);

        assert(currentBreak != (void *)-1);

        if (currentBreak != previousBreak) {
            growthCount++;
        }

        previousBreak = currentBreak;
    }

    void *finalBreak = sbrk(0);

    assert(finalBreak != (void *)-1);
    assert((uintptr_t)finalBreak >= (uintptr_t)initialBreak);

    size_t heapGrowth = (uintptr_t)finalBreak - (uintptr_t)initialBreak;

    for (size_t index = 0; index < BLOCK_COUNT; index++) {
        for (size_t byte = 0; byte < size; byte++) {
            assert(blocks[index][byte] == (unsigned char)(index % 251));
        }
    }

    for (size_t index = 0; index < BLOCK_COUNT; index++) {
        HmmFree(blocks[index]);
    }

    assert(sbrk(0) == initialBreak);

    return (BenchmarkResult){.requestSize = size,
                             .requestedMemory = size * BLOCK_COUNT,
                             .heapGrowth = heapGrowth,
                             .growthCount = growthCount};
}

int main(void)
{
    const size_t sizes[] = {1, 16, 32, 64, 128, 1024};

    const size_t count = sizeof(sizes) / sizeof(sizes[0]);

    BenchmarkResult results[6];

    for (size_t index = 0; index < count; index++) {
        results[index] = benchmark(sizes[index]);
    }

    /*
     * Print only after all allocations have been freed.
     * Avoid interference from libc's own allocator.
     */
    printf("%10s %12s %12s %12s %10s %12s\n", "Size", "Requested", "Heap growth", "Overhead",
           "Growths", "Efficiency");

    for (size_t index = 0; index < count; index++) {
        BenchmarkResult result = results[index];

        size_t overhead = result.heapGrowth - result.requestedMemory;

        double efficiency = 100.0 * result.requestedMemory / result.heapGrowth;

        printf("%10zu %12zu %12zu %12zu %10zu %11.2f%%\n", result.requestSize,
               result.requestedMemory, result.heapGrowth, overhead, result.growthCount, efficiency);
    }

    puts("\nAlignment: PASS");
    puts("Data integrity: PASS");
    puts("Complete heap release: PASS");

    return 0;
}
