#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

#include "Hmm.h"

#define MAX_BLOCKS 4000
#define BLOCK_SIZE 64
#define LARGE_COUNT 16
#define LARGE_SIZE 8192

typedef struct {
    double allocationTime;
    double freeTime;
} Result;

static double currentTime(void)
{
    struct timespec time;

    assert(clock_gettime(CLOCK_MONOTONIC, &time) == 0);

    return time.tv_sec * 1000.0 + time.tv_nsec / 1000000.0;
}

static Result sequentialBenchmark(size_t count)
{
    unsigned char *blocks[MAX_BLOCKS];

    void *initialBreak = sbrk(0);

    assert(initialBreak != (void *)-1);

    double start = currentTime();

    for (size_t index = 0; index < count; index++) {
        blocks[index] = HmmAlloc(BLOCK_SIZE);

        assert(blocks[index] != NULL);

        blocks[index][0] = index % 251;
    }

    double allocationTime = currentTime() - start;

    for (size_t index = 0; index < count; index++) {
        assert(blocks[index][0] == index % 251);
    }

    start = currentTime();

    for (size_t index = count; index > 0; index--) {
        HmmFree(blocks[index - 1]);
    }

    double freeTime = currentTime() - start;

    assert(sbrk(0) == initialBreak);

    return (Result){.allocationTime = allocationTime, .freeTime = freeTime};
}

static double fragmentedBenchmark(size_t count)
{
    unsigned char *blocks[MAX_BLOCKS];
    void *largeBlocks[LARGE_COUNT];

    void *initialBreak = sbrk(0);

    assert(initialBreak != (void *)-1);
    assert(count % 2 == 0);

    for (size_t index = 0; index < count; index++) {
        blocks[index] = HmmAlloc(BLOCK_SIZE);

        assert(blocks[index] != NULL);

        blocks[index][0] = index % 251;
    }

    for (size_t index = 0; index < count; index += 2) {
        HmmFree(blocks[index]);
    }

    double start = currentTime();

    for (size_t index = 0; index < LARGE_COUNT; index++) {
        largeBlocks[index] = HmmAlloc(LARGE_SIZE);

        assert(largeBlocks[index] != NULL);
    }

    double elapsed = currentTime() - start;

    for (size_t index = 1; index < count; index += 2) {
        assert(blocks[index][0] == index % 251);
    }

    for (size_t index = 0; index < LARGE_COUNT; index++) {
        HmmFree(largeBlocks[index]);
    }

    for (size_t index = 1; index < count; index += 2) {
        HmmFree(blocks[index]);
    }

    assert(sbrk(0) == initialBreak);

    return elapsed;
}

int main(void)
{
    const size_t counts[] = {1000, 2000, 4000};

    Result sequential[3];
    double fragmented[3];

    for (size_t index = 0; index < 3; index++) {
        sequential[index] = sequentialBenchmark(counts[index]);

        fragmented[index] = fragmentedBenchmark(counts[index]);
    }

    printf("%10s %15s %15s %18s\n", "Blocks", "Alloc (ms)", "Free (ms)", "Fragmented (ms)");

    for (size_t index = 0; index < 3; index++) {
        printf("%10zu %15.3f %15.3f %18.3f\n", counts[index], sequential[index].allocationTime,
               sequential[index].freeTime, fragmented[index]);
    }

    puts("\nData integrity: PASS");
    puts("Complete heap release: PASS");

    return 0;
}
