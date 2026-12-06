#include "hmmInternal.h"

#include <string.h>

#define FREE_POISON_VALUE 0xDD

void poisonFreePayloadFrom(block *current, size_t offset)
{
#if HMM_ENABLE_POISON
    size_t size = getBlockSize(current);

    if (offset < sizeof(FreeLinks)) {
        offset = sizeof(FreeLinks);
    }

    if (offset < size) {
        memset(blockToPayload(current) + offset, FREE_POISON_VALUE, size - offset);
    }
#else
    (void)current;
    (void)offset;
#endif
}

bool hasValidFreePoison(block *current)
{
#if HMM_ENABLE_POISON
    enum { POISON_CHECK_CHUNK_SIZE = 256 };

    size_t size = getBlockSize(current);

    if (size <= sizeof(FreeLinks)) {
        return true;
    }

    const unsigned char *payload = blockToPayload(current) + sizeof(FreeLinks);

    size_t remaining = size - sizeof(FreeLinks);

    unsigned char expected[POISON_CHECK_CHUNK_SIZE];

    memset(expected, FREE_POISON_VALUE, sizeof(expected));

    while (remaining >= sizeof(expected)) {
        if (memcmp(payload, expected, sizeof(expected)) != 0) {
            return false;
        }

        payload += sizeof(expected);
        remaining -= sizeof(expected);
    }

    return remaining == 0 || memcmp(payload, expected, remaining) == 0;
#else
    (void)current;
    return true;
#endif
}

void checkFreePayload(block *current)
{
#if HMM_ENABLE_POISON
    if (!hasValidFreePoison(current)) {
        static const char message[] = "HMM: freed-memory corruption detected\n";

        reportHeapError(message, sizeof(message) - 1);
    }
#else
    (void)current;
#endif
}
