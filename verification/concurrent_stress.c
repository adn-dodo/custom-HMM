/* Recorded qualification: both profiles passed concurrent stress and core-only TSan.
 * Re-run the test to determine the current result. */

#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "Hmm.h"
#include "hmmInternal.h"

/*
 * The ordinary test exercises libc replacement.
 * Sanitizer builds exercise the core allocator
 * without intercepting the sanitizer runtime.
 */
#ifdef HMM_TEST_CORE_ONLY
#define testMalloc HmmAlloc
#define testCalloc hmmCalloc
#define testRealloc hmmReAlloc
#define testFree HmmFree
#else
#define testMalloc malloc
#define testCalloc calloc
#define testRealloc realloc
#define testFree free
#endif

static void *testAlignedAllocate(size_t alignment, size_t size)
{
#ifdef HMM_TEST_CORE_ONLY
    return allocateAligned(alignment, size);
#else
    void *ptr = NULL;

    if (posix_memalign(&ptr, alignment, size) != 0) {
        return NULL;
    }

    return ptr;
#endif
}

#define THREAD_COUNT 8
#define SLOTS_PER_THREAD 32
#define SLOT_COUNT (THREAD_COUNT * SLOTS_PER_THREAD)
#define ROUNDS 200

typedef struct {
    unsigned char *ptr;
    size_t size;
    unsigned char pattern;
} Allocation;

static Allocation slots[SLOT_COUNT];
static pthread_barrier_t barrier;

static uint32_t nextRandom(uint32_t *state)
{
    uint32_t value = *state;

    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;

    *state = value;

    return value;
}

static size_t randomSize(uint32_t *state)
{
    if (nextRandom(state) % 2 == 0) {
        return 1 + nextRandom(state) % 256;
    }

    return 257 + nextRandom(state) % 7936;
}

static void synchronizeThreads(void)
{
    int result = pthread_barrier_wait(&barrier);

    assert(result == 0 || result == PTHREAD_BARRIER_SERIAL_THREAD);
}

static unsigned char expectedByte(const Allocation *slot, size_t index)
{
    return (unsigned char)(slot->pattern + index % 251);
}

static void fillAllocation(Allocation *slot)
{
    for (size_t index = 0; index < slot->size; index++) {
        slot->ptr[index] = expectedByte(slot, index);
    }
}

static void verifyData(const Allocation *slot, size_t size)
{
    for (size_t index = 0; index < size; index++) {
        assert(slot->ptr[index] == expectedByte(slot, index));
    }
}

/*
 * Purpose: Exercise varied allocation APIs under concurrent load.
 * Logic: Choose a deterministic request and one of ordinary allocation, custom allocation,
 * calloc or aligned allocation; fill with a slot-specific pattern.
 * Expected result: The pointer, requested alignment, zeroing (for calloc) and data checks
 * pass.
 */
static void allocateSlot(Allocation *slot, uint32_t *state, unsigned char pattern)
{
    assert(slot->ptr == NULL);

    size_t size = randomSize(state);
    void *ptr = NULL;

    switch (nextRandom(state) % 4) {
    case 0:
        ptr = testMalloc(size);
        break;

    case 1:
        ptr = HmmAlloc(size);
        break;

    case 2:
        ptr = testCalloc(size, 1);

        assert(ptr != NULL);

        for (size_t index = 0; index < size; index++) {
            assert(((unsigned char *)ptr)[index] == 0);
        }

        break;

    default: {
        size_t alignment = (size_t)16 << (nextRandom(state) % 9);

        ptr = testAlignedAllocate(alignment, size);
        assert(ptr != NULL);
        assert((uintptr_t)ptr % alignment == 0);

        break;
    }
    }

    assert(ptr != NULL);
    assert((uintptr_t)ptr % ALIGNMENT == 0);
    assert(hmmSize(ptr) >= size);

    *slot = (Allocation){.ptr = ptr, .size = size, .pattern = pattern};

    fillAllocation(slot);
}

/*
 * Purpose: Check that concurrent failed growth leaves the object usable.
 * Logic: Attempt an oversized resize while retaining the live slot and verify its data.
 * Expected result: The resize fails, data remains unchanged and libc mode checks ENOMEM.
 */
static void verifyFailedRealloc(Allocation *slot)
{
    size_t oldCapacity = hmmSize(slot->ptr);

    volatile size_t huge = SIZE_MAX;

    errno = 0;

    assert(testRealloc(slot->ptr, huge) == NULL);
#ifndef HMM_TEST_CORE_ONLY
    assert(errno == ENOMEM);
#endif
    assert(hmmSize(slot->ptr) == oldCapacity);

    verifyData(slot, slot->size);
}

/*
 * Purpose: Exercise growth and shrink on allocations made by another thread.
 * Logic: Choose a new size and resize API, occasionally test an oversized request, then
 * check the retained bytes and refill.
 * Expected result: The valid resize succeeds, retained bytes match and new storage is
 * aligned.
 */
static void resizeSlot(Allocation *slot, uint32_t *state)
{
    verifyData(slot, slot->size);

    if (nextRandom(state) % 8 == 0) {
        verifyFailedRealloc(slot);
    }

    size_t newSize;

    if (nextRandom(state) % 2 == 0) {
        newSize = slot->size / 2 + 1;
    } else {
        newSize = slot->size + randomSize(state);
    }

    size_t preserved = slot->size < newSize ? slot->size : newSize;

    unsigned char *resized;

    if (nextRandom(state) % 2 == 0) {
        resized = testRealloc(slot->ptr, newSize);
    } else {
        resized = hmmReAlloc(slot->ptr, newSize);
    }

    assert(resized != NULL);

    slot->ptr = resized;

    verifyData(slot, preserved);

    slot->size = newSize;

    assert((uintptr_t)slot->ptr % ALIGNMENT == 0);
    assert(hmmSize(slot->ptr) >= newSize);

    fillAllocation(slot);
}

/*
 * Purpose: Check cross-thread deallocation across the two APIs.
 * Logic: Validate the slot contents, choose free or HmmFree and clear the slot.
 * Expected result: Data checks pass, errno is preserved where tested and the slot is empty.
 */
static void releaseSlot(Allocation *slot, uint32_t *state)
{
    verifyData(slot, slot->size);

    errno = EBUSY;

    if (nextRandom(state) % 2 == 0) {
        testFree(slot->ptr);
    } else {
        HmmFree(slot->ptr);
    }

    assert(errno == EBUSY);

    *slot = (Allocation){0};
}

/* Called only while all workers are at a barrier. */
/*
 * Purpose: Check global state at a quiescent barrier.
 * Logic: With workers stopped, validate heap, compare every live byte pattern and compare
 * requested address ranges.
 * Expected result: The heap validates and no live allocation overlaps another.
 */
static void verifyAllAllocations(void)
{
    assert(validateHeap());

    for (size_t index = 0; index < SLOT_COUNT; index++) {
        Allocation *slot = &slots[index];

        assert(slot->ptr != NULL);
        assert(hmmSize(slot->ptr) >= slot->size);

        verifyData(slot, slot->size);

        uintptr_t start = (uintptr_t)slot->ptr;

        assert(slot->size <= UINTPTR_MAX - start);

        uintptr_t end = start + slot->size;

        for (size_t other = 0; other < index; other++) {
            uintptr_t otherStart = (uintptr_t)slots[other].ptr;

            assert(slots[other].size <= UINTPTR_MAX - otherStart);

            uintptr_t otherEnd = otherStart + slots[other].size;

            assert(end <= otherStart || otherEnd <= start);
        }
    }
}

/*
 * Purpose: Exercise cross-thread ownership changes with explicit inspection points.
 * Logic: In each of 200 rounds, allocate own 32 slots, resize the neighboring worker's
 * slots, then release them; synchronize between phases.
 * Expected result: All worker operations succeed and barrier ordering prevents test-owned
 * slot races.
 */
static void *worker(void *argument)
{
    size_t id = *(size_t *)argument;

    uint32_t state = UINT32_C(12345) + (uint32_t)id;

    size_t ownStart = id * SLOTS_PER_THREAD;

    size_t neighborStart = ((id + 1) % THREAD_COUNT) * SLOTS_PER_THREAD;

    synchronizeThreads();

    for (size_t round = 0; round < ROUNDS; round++) {

        /* Allocate our own blocks. */
        for (size_t index = 0; index < SLOTS_PER_THREAD; index++) {

            allocateSlot(&slots[ownStart + index], &state,
                         (unsigned char)(ownStart + index + round));
        }

        synchronizeThreads();
        synchronizeThreads();

        /* Resize blocks allocated by another thread. */
        for (size_t index = 0; index < SLOTS_PER_THREAD; index++) {

            resizeSlot(&slots[neighborStart + index], &state);
        }

        synchronizeThreads();
        synchronizeThreads();

        /* Release another thread's allocations. */
        for (size_t index = 0; index < SLOTS_PER_THREAD; index++) {

            releaseSlot(&slots[neighborStart + index], &state);
        }

        synchronizeThreads();
    }

    return NULL;
}

/*
 * Purpose: Verify all eight workers and provide reproducible synchronized inspections.
 * Logic: Start workers, check every live allocation after allocation and resize phases,
 * then join and check all test slots.
 * Expected result: 51200 primary allocations, resizes and frees each complete; 400
 * inspections pass and all test-owned slots are empty. Runtime-owned allocations may
 * remain.
 */
int main(void)
{
    pthread_t threads[THREAD_COUNT];
    size_t ids[THREAD_COUNT];

    assert(pthread_barrier_init(&barrier, NULL, THREAD_COUNT + 1) == 0);

    for (size_t index = 0; index < THREAD_COUNT; index++) {
        ids[index] = index;

        assert(pthread_create(&threads[index], NULL, worker, &ids[index]) == 0);
    }

    synchronizeThreads();

    for (size_t round = 0; round < ROUNDS; round++) {
        synchronizeThreads();

        verifyAllAllocations();

        synchronizeThreads();

        synchronizeThreads();

        verifyAllAllocations();

        synchronizeThreads();

        synchronizeThreads();
    }

    for (size_t index = 0; index < THREAD_COUNT; index++) {
        assert(pthread_join(threads[index], NULL) == 0);
    }

    assert(pthread_barrier_destroy(&barrier) == 0);

    for (size_t index = 0; index < SLOT_COUNT; index++) {
        assert(slots[index].ptr == NULL);
    }

    assert(validateHeap());

    puts("Concurrent randomized allocation: PASS");
    puts("Concurrent calloc: PASS");
    puts("Concurrent aligned allocation: PASS");
    puts("Cross-thread realloc: PASS");
    puts("Realloc growth and shrinking: PASS");
    puts("Failed realloc preservation: PASS");
    puts("Cross-thread deallocation: PASS");
    puts("Errno preservation: PASS");
    puts("Non-overlapping allocations: PASS");
    puts("Live data integrity: PASS");
    puts("Synchronized heap validation: PASS");
    puts("All test-owned allocations released: PASS");
    puts("Final heap integrity: PASS");

    printf("\nThreads: %d\n", THREAD_COUNT);
    printf("Rounds: %d\n", ROUNDS);
    printf("Primary allocations: %d\n", SLOT_COUNT * ROUNDS);
    printf("Cross-thread reallocations: %d\n", SLOT_COUNT * ROUNDS);
    printf("Cross-thread deallocations: %d\n", SLOT_COUNT * ROUNDS);
    printf("Full allocation inspection points: %d\n", ROUNDS * 2);

    return 0;
}
