#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "hmmInternal.h"

#define MIB (1024 * 1024)

int main(void)
{
    /* Empty index. */
    assert(getBlockIndexCapacity() == 0);
    assert(!isRegisteredBlockOffset(0));
    assert(!registerBlockOffset(0));

    /* Initial storage. */
    assert(reserveBlockIndex(4096));
    assert(getBlockIndexCapacity() >= 32);
    assert(!isRegisteredBlockOffset(0));

    size_t initialCapacity = getBlockIndexCapacity();

    /* Register legitimate block boundaries. */
    assert(registerBlockOffset(0));
    assert(registerBlockOffset(2 * ALIGNMENT));
    assert(registerBlockOffset(4 * ALIGNMENT));

    assert(isRegisteredBlockOffset(0));
    assert(isRegisteredBlockOffset(2 * ALIGNMENT));
    assert(isRegisteredBlockOffset(4 * ALIGNMENT));

    /* Reject an interior or unaligned offset. */
    assert(!isRegisteredBlockOffset(ALIGNMENT));
    assert(!isRegisteredBlockOffset(1));
    assert(!registerBlockOffset(1));

    /* Reject duplicate registration. */
    assert(!registerBlockOffset(0));

    /* Remove an absorbed block. */
    assert(unregisterBlockOffset(2 * ALIGNMENT));
    assert(!isRegisteredBlockOffset(2 * ALIGNMENT));
    assert(!unregisterBlockOffset(2 * ALIGNMENT));

    bool allocated;

    assert(getBlockIndexAllocationState(0, &allocated));
    assert(!allocated);

    assert(setBlockIndexAllocated(0, true));
    assert(getBlockIndexAllocationState(0, &allocated));
    assert(allocated);

    assert(!setBlockIndexAllocated(ALIGNMENT, true));
    assert(!getBlockIndexAllocationState(ALIGNMENT, &allocated));

    /* Expansion must preserve existing bits. */
    assert(reserveBlockIndex(2 * MIB));

    assert(getBlockIndexCapacity() > initialCapacity);

    assert(isRegisteredBlockOffset(0));
    assert(isRegisteredBlockOffset(4 * ALIGNMENT));
    assert(!isRegisteredBlockOffset(2 * ALIGNMENT));

    assert(getBlockIndexAllocationState(0, &allocated));
    assert(allocated);

    assert(registerBlockOffset(MIB));
    assert(isRegisteredBlockOffset(MIB));

    /* Reject offsets beyond the bitmap capacity. */
    assert(!isRegisteredBlockOffset(SIZE_MAX & ~(size_t)(ALIGNMENT - 1)));

    assert(!registerBlockOffset(SIZE_MAX & ~(size_t)(ALIGNMENT - 1)));

    /* Record the index's capacity. */
    size_t expandedCapacity = getBlockIndexCapacity();

    /* Cleanup. */
    assert(releaseBlockIndex());
    assert(getBlockIndexCapacity() == 0);
    assert(!isRegisteredBlockOffset(0));

    /* Repeated cleanup must be safe. */
    assert(releaseBlockIndex());

    /* Reinitialization must not retain old bits. */
    assert(reserveBlockIndex(4096));
    assert(!isRegisteredBlockOffset(0));
    assert(!isRegisteredBlockOffset(4 * ALIGNMENT));
    assert(releaseBlockIndex());

    puts("Empty index: PASS");
    puts("Index initialization: PASS");
    puts("Block registration: PASS");
    puts("Interior offset detection: PASS");
    puts("Alignment validation: PASS");
    puts("Duplicate registration detection: PASS");
    puts("Block removal: PASS");
    puts("Index expansion: PASS");
    puts("Metadata preservation during expansion: PASS");
    puts("Out-of-bounds offset detection: PASS");
    puts("Index cleanup: PASS");
    puts("Index reinitialization: PASS");

    printf("\nInitial capacity:  %zu bytes\n", initialCapacity);

    printf("Expanded capacity: %zu bytes\n", expandedCapacity);

    printf("Block header size: %zu bytes\n", (size_t)HEADER_SIZE);

    return 0;
}
