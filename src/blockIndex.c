#define _DEFAULT_SOURCE

#include "hmmInternal.h"

#include <limits.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>

#define INDEX_INITIAL_BYTES 4096
#define INDEX_SLOTS_PER_BYTE (CHAR_BIT / 2)

_Static_assert(CHAR_BIT == 8, "Block index requires 8-bit bytes");

static unsigned char *blockIndex = NULL;
static size_t indexCapacity = 0;
static size_t registeredBlockCount = 0;

bool reserveBlockIndex(size_t heapBytes)
{
    size_t slots = heapBytes / ALIGNMENT;

    if (heapBytes % ALIGNMENT != 0) {
        slots++;
    }

    size_t requiredBytes = slots / INDEX_SLOTS_PER_BYTE;

    if (slots % INDEX_SLOTS_PER_BYTE != 0) {
        requiredBytes++;
    }

    if (requiredBytes <= indexCapacity) {
        return true;
    }

    size_t newCapacity = indexCapacity;

    if (newCapacity == 0) {
        newCapacity = INDEX_INITIAL_BYTES;
    }

    while (newCapacity < requiredBytes) {
        if (newCapacity > SIZE_MAX / 2) {
            newCapacity = requiredBytes;
            break;
        }

        newCapacity *= 2;
    }

    void *mapping =
        mmap(NULL, newCapacity, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (mapping == MAP_FAILED) {
        return false;
    }

    unsigned char *newIndex = mapping;

    if (blockIndex != NULL) {
        memcpy(newIndex, blockIndex, indexCapacity);

        if (munmap(blockIndex, indexCapacity) != 0) {
            munmap(newIndex, newCapacity);
            return false;
        }
    }

    blockIndex = newIndex;
    indexCapacity = newCapacity;

    return true;
}

static bool getIndexLocation(size_t offset, size_t *byteIndex, unsigned char *mask)
{
    if (blockIndex == NULL || offset % ALIGNMENT != 0) {
        return false;
    }

    size_t slot = offset / ALIGNMENT;

    *byteIndex = slot / INDEX_SLOTS_PER_BYTE;

    if (*byteIndex >= indexCapacity) {
        return false;
    }

    *mask = (unsigned char)(1u << (2 * (slot % INDEX_SLOTS_PER_BYTE)));

    return true;
}

bool isRegisteredBlockOffset(size_t offset)
{
    size_t byteIndex;
    unsigned char mask;

    if (!getIndexLocation(offset, &byteIndex, &mask)) {
        return false;
    }

    return (blockIndex[byteIndex] & mask) != 0;
}

bool registerBlockOffset(size_t offset)
{
    size_t byteIndex;
    unsigned char mask;

    if (!getIndexLocation(offset, &byteIndex, &mask)) {
        return false;
    }

    if (blockIndex[byteIndex] & (mask | (mask << 1))) {
        return false;
    }

    blockIndex[byteIndex] |= mask;
    registeredBlockCount++;

    return true;
}

bool unregisterBlockOffset(size_t offset)
{
    size_t byteIndex;
    unsigned char mask;

    if (!getIndexLocation(offset, &byteIndex, &mask)) {
        return false;
    }

    if (!(blockIndex[byteIndex] & mask)) {
        return false;
    }

    blockIndex[byteIndex] &= (unsigned char)~(mask | (mask << 1));
    registeredBlockCount--;

    return true;
}

size_t getBlockIndexCapacity(void)
{
    return indexCapacity;
}

bool releaseBlockIndex(void)
{
    if (blockIndex == NULL) {
        return true;
    }

    if (munmap(blockIndex, indexCapacity) != 0) {
        return false;
    }

    blockIndex = NULL;
    indexCapacity = 0;
    registeredBlockCount = 0;

    return true;
}

size_t getBlockIndexCount(void)
{
    return registeredBlockCount;
}

bool setBlockIndexAllocated(size_t offset, bool allocated)
{
    size_t byteIndex;
    unsigned char mask;

    if (!getIndexLocation(offset, &byteIndex, &mask) || !(blockIndex[byteIndex] & mask)) {
        return false;
    }

    unsigned char allocationMask = (unsigned char)(mask << 1);

    if (allocated) {
        blockIndex[byteIndex] |= allocationMask;
    } else {
        blockIndex[byteIndex] &= (unsigned char)~allocationMask;
    }

    return true;
}

bool getBlockIndexAllocationState(size_t offset, bool *allocated)
{
    size_t byteIndex;
    unsigned char mask;

    if (allocated == NULL || !getIndexLocation(offset, &byteIndex, &mask) ||
        !(blockIndex[byteIndex] & mask)) {
        return false;
    }

    *allocated = (blockIndex[byteIndex] & (mask << 1)) != 0;

    return true;
}
