#define _DEFAULT_SOURCE

#include <assert.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Hmm.h"
#include "hmmInternal.h"

#define THREAD_COUNT 8
#define BLOCK_COUNT 32
#define ROUNDS 100

typedef struct {
    unsigned char *ptr;
    size_t size;
    unsigned char pattern;
} Allocation;

static Allocation allocations[THREAD_COUNT][BLOCK_COUNT];

static pthread_barrier_t barrier;

static void synchronizeThreads(void)
{
    int result = pthread_barrier_wait(&barrier);

    assert(result == 0 || result == PTHREAD_BARRIER_SERIAL_THREAD);
}

static void verifyData(const Allocation *allocation)
{
    for (size_t index = 0; index < allocation->size; index++) {
        assert(allocation->ptr[index] == allocation->pattern);
    }
}

static void *worker(void *argument)
{
    size_t id = (size_t)(uintptr_t)argument;

    synchronizeThreads();

    for (size_t round = 0; round < ROUNDS; round++) {
        for (size_t index = 0; index < BLOCK_COUNT; index++) {
            Allocation *current = &allocations[id][index];

            current->size = 32 + (id * 13 + index * 37 + round * 11) % 512;

            current->pattern = (unsigned char)((id + index + round) % 251 + 1);

            if (index % 2 == 0) {
                current->ptr = HmmAlloc(current->size);
            } else {
                current->ptr = malloc(current->size);
            }

            assert(current->ptr != NULL);

            assert((uintptr_t)current->ptr % ALIGNMENT == 0);

            memset(current->ptr, current->pattern, current->size);

            assert(hmmSize(current->ptr) >= current->size);
        }

        /* Exercise realloc concurrently. */
        for (size_t index = 0; index < BLOCK_COUNT; index++) {
            Allocation *current = &allocations[id][index];

            verifyData(current);

            size_t newSize = current->size + 128;

            unsigned char *resized = hmmReAlloc(current->ptr, newSize);

            assert(resized != NULL);

            current->ptr = resized;

            verifyData(current);

            current->size = newSize;

            memset(current->ptr, current->pattern, current->size);
        }

        /* Exercise calloc concurrently. */
        unsigned char *zeroed = calloc(16, 16);

        assert(zeroed != NULL);

        for (size_t index = 0; index < 256; index++) {
            assert(zeroed[index] == 0);
        }

        free(zeroed);

        /*
         * Publish all allocations before another
         * thread accesses them.
         */
        synchronizeThreads();

        size_t owner = (id + 1) % THREAD_COUNT;

        /*
         * Each thread verifies and frees allocations
         * created by another thread.
         */
        for (size_t index = 0; index < BLOCK_COUNT; index++) {
            Allocation *current = &allocations[owner][index];

            verifyData(current);

            if (index % 2 == 0) {
                free(current->ptr);
            } else {
                HmmFree(current->ptr);
            }

            current->ptr = NULL;
        }

        synchronizeThreads();
    }

    return NULL;
}

int main(void)
{
    pthread_t threads[THREAD_COUNT];

    assert(pthread_barrier_init(&barrier, NULL, THREAD_COUNT) == 0);

    for (size_t index = 0; index < THREAD_COUNT; index++) {
        assert(pthread_create(&threads[index], NULL, worker, (void *)(uintptr_t)index) == 0);
    }

    for (size_t index = 0; index < THREAD_COUNT; index++) {
        assert(pthread_join(threads[index], NULL) == 0);
    }

    assert(pthread_barrier_destroy(&barrier) == 0);

    /* No worker is accessing the allocator now. */
    assert(validateHeap());

    puts("Concurrent allocation: PASS");
    puts("Concurrent deallocation: PASS");
    puts("Concurrent realloc: PASS");
    puts("Concurrent calloc: PASS");
    puts("Cross-thread deallocation: PASS");
    puts("Alignment: PASS");
    puts("Data integrity: PASS");
    puts("Final heap integrity: PASS");

    printf("\nThreads: %d\n", THREAD_COUNT);
    printf("Rounds: %d\n", ROUNDS);
    printf("Primary allocations: %d\n", THREAD_COUNT * BLOCK_COUNT * ROUNDS);

    return 0;
}
