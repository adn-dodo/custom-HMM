#include "hmmInternal.h"

#include <stdint.h>
#include <string.h>

#if HMM_ENABLE_CANARIES

#define CANARY_VALUE UINT64_C(0xA7D39E5B82C614F0)
#define GUARD_OVERHEAD (sizeof(uint64_t) + sizeof(size_t))

static _Noreturn void reportGuardCorruption(void)
{
    static const char message[] = "HMM: allocation guard corruption detected\n";

    reportHeapError(message, sizeof(message) - 1);
}

static uint64_t calculateCanary(const block *current, size_t requested)
{
    return CANARY_VALUE ^ (uint64_t)(uintptr_t)current ^ (uint64_t)requested;
}

#endif

size_t getGuardedAllocationSize(size_t requested)
{
#if HMM_ENABLE_CANARIES
    if (requested > SIZE_MAX - GUARD_OVERHEAD) {
        return 0;
    }

    return requested + GUARD_OVERHEAD;
#else
    return requested;
#endif
}

size_t getUserCapacity(const block *current)
{
    size_t capacity = getBlockSize(current);

#if HMM_ENABLE_CANARIES
    if (capacity < GUARD_OVERHEAD) {
        return 0;
    }

    capacity -= GUARD_OVERHEAD;
#endif

    return capacity;
}

void writeAllocationGuard(block *current, size_t requested)
{
#if HMM_ENABLE_CANARIES
    if (requested == 0 || requested > getUserCapacity(current)) {
        reportGuardCorruption();
    }

    unsigned char *payload = blockToPayload(current);

    uint64_t canary = calculateCanary(current, requested);

    memcpy(payload + requested, &canary, sizeof(canary));

    memcpy(payload + getBlockSize(current) - sizeof(requested), &requested, sizeof(requested));
#else
    (void)current;
    (void)requested;
#endif
}

static bool readGuardedUserSize(block *current, size_t *result)
{
#if HMM_ENABLE_CANARIES
    size_t capacity = getUserCapacity(current);

    if (capacity == 0) {
        return false;
    }

    unsigned char *payload = blockToPayload(current);
    size_t requested;

    memcpy(&requested, payload + getBlockSize(current) - sizeof(requested), sizeof(requested));

    if (requested == 0 || requested > capacity) {
        return false;
    }

    uint64_t actualCanary;

    memcpy(&actualCanary, payload + requested, sizeof(actualCanary));

    if (actualCanary != calculateCanary(current, requested)) {
        return false;
    }

    *result = requested;
#else
    *result = getBlockSize(current);
#endif

    return true;
}

bool hasValidAllocationGuard(block *current)
{
    size_t requested;

    return readGuardedUserSize(current, &requested);
}

size_t getCheckedUserSize(block *current)
{
    size_t requested;

    if (!readGuardedUserSize(current, &requested)) {
        static const char message[] = "HMM: allocation guard corruption detected\n";

        reportHeapError(message, sizeof(message) - 1);
    }

    return requested;
}
