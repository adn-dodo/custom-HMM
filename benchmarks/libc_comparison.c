#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SLOT_COUNT 256
#define OPERATIONS 100000

typedef struct {
    unsigned char *ptr;
    size_t size;
    unsigned char pattern;
} Allocation;

typedef struct {
    uint64_t elapsed;
    size_t count;
} Measurement;

static uint32_t nextRandom(uint32_t *state)
{
    uint32_t value = *state;

    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;

    *state = value;

    return value;
}

static uint64_t nowNs(void)
{
    struct timespec time;

    assert(clock_gettime(CLOCK_MONOTONIC, &time) == 0);

    return (uint64_t)time.tv_sec * UINT64_C(1000000000) + (uint64_t)time.tv_nsec;
}

static size_t randomSize(unsigned workload, uint32_t *state)
{
    uint32_t value = nextRandom(state);

    switch (workload) {
    case 0:
        return 1 + value % 256;

    case 1:
        if (value % 4 != 0) {
            return 1 + nextRandom(state) % 256;
        }

        return 257 + nextRandom(state) % 7936;

    default:
        if (value % 2 == 0) {
            return 16 + nextRandom(state) % 113;
        }

        return 4096 + nextRandom(state) % 4097;
    }
}

static void verifyBytes(const unsigned char *ptr, size_t size, unsigned char pattern)
{
    for (size_t index = 0; index < size; index++) {
        assert(ptr[index] == pattern);
    }
}

static void recordMeasurement(Measurement *measurement, uint64_t elapsed)
{
    measurement->elapsed += elapsed;
    measurement->count++;
}

int main(int argc, char **argv)
{
    assert(argc == 2);

    unsigned workload = (unsigned)(argv[1][0] - '0');

    assert(workload < 3);

    Allocation slots[SLOT_COUNT] = {0};

    Measurement allocation = {0};
    Measurement reallocation = {0};
    Measurement deallocation = {0};

    uint32_t state = UINT32_C(12345);

    uint64_t workloadStart = nowNs();

    for (size_t operation = 0; operation < OPERATIONS; operation++) {

        size_t index = nextRandom(&state) % SLOT_COUNT;

        Allocation *slot = &slots[index];

        if (slot->ptr == NULL) {
            size_t size = randomSize(workload, &state);

            int zeroInitialize = nextRandom(&state) % 4 == 0;

            uint64_t start = nowNs();

            unsigned char *ptr = zeroInitialize ? calloc(size, 1) : malloc(size);

            recordMeasurement(&allocation, nowNs() - start);

            assert(ptr != NULL);

            assert((uintptr_t)ptr % _Alignof(max_align_t) == 0);

            if (zeroInitialize) {
                verifyBytes(ptr, size, 0);
            }

            slot->ptr = ptr;
            slot->size = size;
            slot->pattern = (unsigned char)(operation + index);

            memset(ptr, slot->pattern, size);

        } else {
            verifyBytes(slot->ptr, slot->size, slot->pattern);

            if (nextRandom(&state) % 2 == 0) {
                uint64_t start = nowNs();

                free(slot->ptr);

                recordMeasurement(&deallocation, nowNs() - start);

                *slot = (Allocation){0};

            } else {
                size_t newSize = randomSize(workload, &state);

                size_t preserved = slot->size < newSize ? slot->size : newSize;

                uint64_t start = nowNs();

                unsigned char *ptr = realloc(slot->ptr, newSize);

                recordMeasurement(&reallocation, nowNs() - start);

                assert(ptr != NULL);

                assert((uintptr_t)ptr % _Alignof(max_align_t) == 0);

                verifyBytes(ptr, preserved, slot->pattern);

                slot->ptr = ptr;
                slot->size = newSize;

                memset(ptr, slot->pattern, newSize);
            }
        }
    }

    for (size_t index = 0; index < SLOT_COUNT; index++) {
        if (slots[index].ptr != NULL) {
            verifyBytes(slots[index].ptr, slots[index].size, slots[index].pattern);

            free(slots[index].ptr);
        }
    }

    uint64_t total = nowNs() - workloadStart;

    assert(allocation.count + reallocation.count + deallocation.count == OPERATIONS);

    printf("%zu,%zu,%zu,%.2f,%.2f,%.2f,%.6f\n", allocation.count, reallocation.count,
           deallocation.count, (double)allocation.elapsed / allocation.count,
           (double)reallocation.elapsed / reallocation.count,
           (double)deallocation.elapsed / deallocation.count, (double)total / 1e9);

    return 0;
}
