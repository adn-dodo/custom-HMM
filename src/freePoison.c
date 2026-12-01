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
    size_t size = getBlockSize(current);

    const unsigned char *payload = blockToPayload(current);

    for (size_t index = sizeof(FreeLinks); index < size; index++) {
        if (payload[index] != FREE_POISON_VALUE) {
            return false;
        }
    }
#else
    (void)current;
#endif

    return true;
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
