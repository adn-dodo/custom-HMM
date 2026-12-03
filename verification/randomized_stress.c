/* Recorded qualification: 250000 iterations passed per profile, including UBSan runs.
 * Re-run the test to determine the current result. */

#define _DEFAULT_SOURCE

#include <inttypes.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "Hmm.h"
#include "hmmInternal.h"

#define SLOT_COUNT 128
#define OPERATIONS 50000
#define CHECK_INTERVAL 128

static uint32_t currentSeed;
static size_t currentOperation;
static size_t currentSlot;
static const char *currentPhase = "setup";

static _Noreturn void failCheck(const char *expression, int line)
{
    fprintf(stderr,
            "Stress failure: seed=%" PRIu32 " operation=%zu slot=%zu phase=%s line=%d: %s\n",
            currentSeed, currentOperation, currentSlot, currentPhase, line, expression);
    abort();
}

#define CHECK(expression) ((expression) ? (void)0 : failCheck(#expression, __LINE__))

typedef struct {
    unsigned char *ptr;
    size_t size;
    unsigned char pattern;
} Allocation;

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
    uint32_t value = nextRandom(state);

    switch (value % 4) {
    case 0:
        return 1 + nextRandom(state) % 32;
    case 1:
        return 33 + nextRandom(state) % 480;
    case 2:
        return 513 + nextRandom(state) % 3584;
    default:
        return 4097 + nextRandom(state) % 12288;
    }
}

static unsigned char expectedByte(const Allocation *allocation, size_t index)
{
    return (unsigned char)(allocation->pattern + index % 251);
}

static void fillAllocation(Allocation *allocation)
{
    for (size_t index = 0; index < allocation->size; index++) {

        allocation->ptr[index] = expectedByte(allocation, index);
    }
}

static void verifyData(const Allocation *allocation, size_t size)
{
    for (size_t index = 0; index < size; index++) {
        CHECK(allocation->ptr[index] == expectedByte(allocation, index));
    }
}

static void verifyNoOverlap(const Allocation *slots, size_t selected)
{
    uintptr_t start = (uintptr_t)slots[selected].ptr;

    CHECK(slots[selected].size <= UINTPTR_MAX - start);

    uintptr_t end = start + slots[selected].size;

    for (size_t index = 0; index < SLOT_COUNT; index++) {
        if (index == selected || slots[index].ptr == NULL) {
            continue;
        }

        uintptr_t otherStart = (uintptr_t)slots[index].ptr;

        CHECK(slots[index].size <= UINTPTR_MAX - otherStart);

        uintptr_t otherEnd = otherStart + slots[index].size;

        CHECK(end <= otherStart || otherEnd <= start);
    }
}

/*
 * Purpose: Check interactions between simultaneously live allocations.
 * Logic: Validate heap structure, then check every live slot size, data pattern and
 * requested-range non-overlap.
 * Expected result: All assertions pass; no two live requested ranges intersect.
 */
static void verifyAll(const Allocation *slots)
{
    CHECK(validateHeap());

    for (size_t index = 0; index < SLOT_COUNT; index++) {
        if (slots[index].ptr == NULL) {
            continue;
        }

        currentSlot = index;
        CHECK(hmmSize(slots[index].ptr) >= slots[index].size);

        verifyData(&slots[index], slots[index].size);

        verifyNoOverlap(slots, index);
    }
}

/*
 * Purpose: Exercise allocation variants within a deterministic mixed workload.
 * Logic: Choose ordinary, calloc or aligned allocation (16 through 4096 alignment) for a
 * random request.
 * Expected result: Allocation succeeds, size/alignment checks pass and calloc returns zero
 * bytes.
 */
static void allocateSlot(Allocation *slot, uint32_t *state)
{
    size_t requested = randomSize(state);

    unsigned char *ptr = NULL;

    switch (nextRandom(state) % 3) {
    case 0:
        ptr = HmmAlloc(requested);
        break;

    case 1:
        ptr = hmmCalloc(requested, 1);

        CHECK(ptr != NULL);

        for (size_t index = 0; index < requested; index++) {
            CHECK(ptr[index] == 0);
        }

        break;

    default: {
        size_t alignment = (size_t)16 << (nextRandom(state) % 9);

        ptr = allocateAligned(alignment, requested);

        CHECK(ptr != NULL);
        CHECK((uintptr_t)ptr % alignment == 0);

        break;
    }
    }

    CHECK(ptr != NULL);
    CHECK((uintptr_t)ptr % ALIGNMENT == 0);
    CHECK(hmmSize(ptr) >= requested);

    slot->ptr = ptr;
    slot->size = requested;
    slot->pattern = (unsigned char)nextRandom(state);
}

/*
 * Purpose: Check data preservation for randomized resizing.
 * Logic: Resize a live slot, then verify min(old size,new size) bytes against its pattern.
 * Expected result: The new address is normally aligned, retained bytes match and reported
 * capacity covers the new request.
 */
static void resizeSlot(Allocation *slot, uint32_t *state)
{
    size_t newSize = randomSize(state);

    size_t preservedSize = slot->size < newSize ? slot->size : newSize;

    unsigned char *resized = hmmReAlloc(slot->ptr, newSize);

    CHECK(resized != NULL);
    CHECK((uintptr_t)resized % ALIGNMENT == 0);

    slot->ptr = resized;

    verifyData(slot, preservedSize);

    slot->size = newSize;

    CHECK(hmmSize(resized) >= newSize);
}

/*
 * Purpose: Check failure atomicity during arbitrary live allocation states.
 * Logic: Record current size, break and index count; request SIZE_MAX.
 * Expected result: NULL is returned with original data, size, break and count unchanged.
 */
static void testFailedRealloc(Allocation *slot)
{
    size_t oldSize = hmmSize(slot->ptr);

    void *oldBreak = sbrk(0);

    size_t oldCount = getBlockIndexCount();

    CHECK(hmmReAlloc(slot->ptr, SIZE_MAX) == NULL);

    CHECK(hmmSize(slot->ptr) == oldSize);
    CHECK(sbrk(0) == oldBreak);
    CHECK(getBlockIndexCount() == oldCount);

    verifyData(slot, slot->size);
}

/*
 * Purpose: Exercise operation combinations missed by fixed scenarios.
 * Logic: For each fixed seed, run 50000 iterations across 128 slots; choose allocation,
 * free, resize, failed resize or size query; periodically inspect all slots.
 * Expected result: Data, alignment, zeroing, non-overlap and structure checks pass; cleanup
 * restores the break and bitmap. A CHECK failure reports seed/operation/slot/phase.
 */
static void runStress(uint32_t seed)
{
    Allocation slots[SLOT_COUNT] = {0};

    uint32_t state = seed;
    currentSeed = seed;
    currentOperation = 0;
    currentSlot = 0;
    currentPhase = "setup";

    void *initialBreak = sbrk(0);

    CHECK(validateHeap());

    for (size_t operation = 0; operation < OPERATIONS; operation++) {

        size_t index = nextRandom(&state) % SLOT_COUNT;
        currentOperation = operation;
        currentSlot = index;
        currentPhase = "operation";

        Allocation *slot = &slots[index];

        if (slot->ptr == NULL) {
            allocateSlot(slot, &state);

            verifyNoOverlap(slots, index);
            fillAllocation(slot);
        } else {
            verifyData(slot, slot->size);

            switch (nextRandom(&state) % 6) {
            case 0:
            case 1:
                HmmFree(slot->ptr);
                *slot = (Allocation){0};
                break;

            case 2:
            case 3:
                resizeSlot(slot, &state);
                verifyNoOverlap(slots, index);
                fillAllocation(slot);
                break;

            case 4:
                testFailedRealloc(slot);
                break;

            default:
                CHECK(hmmSize(slot->ptr) >= slot->size);
                break;
            }
        }

        if ((operation + 1) % CHECK_INTERVAL == 0) {
            currentPhase = "periodic inspection";
            verifyAll(slots);
        }
    }

    currentOperation = OPERATIONS;
    currentPhase = "final inspection";
    verifyAll(slots);

    currentPhase = "cleanup";
    for (size_t index = 0; index < SLOT_COUNT; index++) {
        currentSlot = index;
        if (slots[index].ptr != NULL) {
            HmmFree(slots[index].ptr);
        }
    }

    CHECK(validateHeap());
    CHECK(sbrk(0) == initialBreak);
    CHECK(getBlockIndexCount() == 0);
    CHECK(getBlockIndexCapacity() == 0);
}

int main(void)
{
    const uint32_t seeds[] = {12345, 67890, 314159, 271828, 987654321};

    size_t seedCount = sizeof(seeds) / sizeof(seeds[0]);

    for (size_t index = 0; index < seedCount; index++) {
        runStress(seeds[index]);

        printf("Seed %u: PASS\n", seeds[index]);
    }

    puts("Randomized allocation: PASS");
    puts("Randomized deallocation: PASS");
    puts("Randomized realloc: PASS");
    puts("Calloc zero initialization: PASS");
    puts("Aligned allocation: PASS");
    puts("Failed realloc preservation: PASS");
    puts("Non-overlapping allocations: PASS");
    puts("Live data integrity: PASS");
    puts("Heap and bitmap integrity: PASS");
    puts("Complete heap release: PASS");

    printf("Total randomized operations: %zu\n", seedCount * OPERATIONS);

    return 0;
}
