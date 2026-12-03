/* Recorded result: PASS in the isolated comment-audit run (make verify).
 * Re-run the test to determine the current result. */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "hmmInternal.h"

#define MIB (1024 * 1024)

/*
 * Purpose: Test the bitmap independently of allocation and heap growth.
 * Logic: Exercise reservation, membership, state, expansion and release below.
 * Expected result: Every check succeeds; cleanup leaves no mapping.
 */
int main(void)
{
    /* Without a mapping no boundary exists: lookup and registration must fail. */
    assert(getBlockIndexCapacity() == 0);
    assert(!isRegisteredBlockOffset(0));
    assert(!registerBlockOffset(0));

    /* Reserve space for 4096 heap bytes; capacity must cover the required bits and
     * start clear. */
    assert(reserveBlockIndex(4096));
    assert(getBlockIndexCapacity() >= 32);
    assert(!isRegisteredBlockOffset(0));

    size_t initialCapacity = getBlockIndexCapacity();

    /* Register three aligned offsets; each must become independently discoverable. */
    assert(registerBlockOffset(0));
    assert(registerBlockOffset(2 * ALIGNMENT));
    assert(registerBlockOffset(4 * ALIGNMENT));

    assert(isRegisteredBlockOffset(0));
    assert(isRegisteredBlockOffset(2 * ALIGNMENT));
    assert(isRegisteredBlockOffset(4 * ALIGNMENT));

    /* An aligned but unregistered interior offset and an unaligned byte must not
     * resolve; registration of the latter must fail. */
    assert(!isRegisteredBlockOffset(ALIGNMENT));
    assert(!isRegisteredBlockOffset(1));
    assert(!registerBlockOffset(1));

    /* Registering offset zero twice must fail, avoiding a duplicate count. */
    assert(!registerBlockOffset(0));

    /* Unregister the middle boundary; lookup and repeated removal must fail. */
    assert(unregisterBlockOffset(2 * ALIGNMENT));
    assert(!isRegisteredBlockOffset(2 * ALIGNMENT));
    assert(!unregisterBlockOffset(2 * ALIGNMENT));

    /* A registered boundary starts free; setting its allocated bit must
     * succeed, but state queries and updates of unregistered slots must fail. */
    bool allocated;

    assert(getBlockIndexAllocationState(0, &allocated));
    assert(!allocated);

    assert(setBlockIndexAllocated(0, true));
    assert(getBlockIndexAllocationState(0, &allocated));
    assert(allocated);

    assert(!setBlockIndexAllocated(ALIGNMENT, true));
    assert(!getBlockIndexAllocationState(ALIGNMENT, &allocated));

    /* Reserve coverage for 2 MiB; capacity must grow, live registrations/state survive
     * and removed boundaries stay absent. */
    assert(reserveBlockIndex(2 * MIB));

    assert(getBlockIndexCapacity() > initialCapacity);

    assert(isRegisteredBlockOffset(0));
    assert(isRegisteredBlockOffset(4 * ALIGNMENT));
    assert(!isRegisteredBlockOffset(2 * ALIGNMENT));

    assert(getBlockIndexAllocationState(0, &allocated));
    assert(allocated);

    assert(registerBlockOffset(MIB));
    assert(isRegisteredBlockOffset(MIB));

    /* An aligned offset near SIZE_MAX must be rejected without indexing out of bounds. */
    assert(!isRegisteredBlockOffset(SIZE_MAX & ~(size_t)(ALIGNMENT - 1)));

    assert(!registerBlockOffset(SIZE_MAX & ~(size_t)(ALIGNMENT - 1)));

    /* Record the index's capacity. */
    size_t expandedCapacity = getBlockIndexCapacity();

    /* Release the mapping; capacity must become zero and former offsets must not
     * resolve. */
    assert(releaseBlockIndex());
    assert(getBlockIndexCapacity() == 0);
    assert(!isRegisteredBlockOffset(0));

    /* A second release of the empty index must succeed. */
    assert(releaseBlockIndex());

    /* Reserve again after release; previous registrations must be absent. */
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
