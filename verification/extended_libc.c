/* Recorded result: PASS in the isolated comment-audit run (make verify-libc).
 * Re-run the test to determine the current result. */

#define _GNU_SOURCE

#include <assert.h>
#include <dlfcn.h>
#include <errno.h>
#include <malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/*
 * Purpose: Prevent partial replacement of the extended libc interface.
 * Logic: Resolve all 12 allocation/deallocation symbols and compare their object bases with
 * HmmAlloc.
 * Expected result: Each symbol exists and originates in HMM.
 */
static void testInterposition(void)
{
    const char *symbols[] = {"malloc",         "calloc",        "realloc",    "free",
                             "posix_memalign", "aligned_alloc", "memalign",   "malloc_usable_size",
                             "valloc",         "pvalloc",       "free_sized", "free_aligned_sized"};

    void *allocator = dlsym(RTLD_DEFAULT, "HmmAlloc");

    Dl_info allocatorInfo;

    assert(allocator != NULL);
    assert(dladdr(allocator, &allocatorInfo) != 0);

    for (size_t index = 0; index < sizeof(symbols) / sizeof(symbols[0]); index++) {

        void *symbol = dlsym(RTLD_DEFAULT, symbols[index]);

        Dl_info symbolInfo;

        assert(symbol != NULL);
        assert(dladdr(symbol, &symbolInfo) != 0);

        assert(symbolInfo.dli_fbase == allocatorInfo.dli_fbase);
    }

    puts("All 12 allocation symbols interposed: PASS");
}

static void checkAllocation(void *ptr, size_t alignment, size_t size)
{
    assert(ptr != NULL);

    assert((uintptr_t)ptr % alignment == 0);
    assert(malloc_usable_size(ptr) >= size);

    memset(ptr, 0xAB, size);

    unsigned char *data = ptr;

    for (size_t index = 0; index < size; index++) {
        assert(data[index] == 0xAB);
    }

    free(ptr);
}

/*
 * Purpose: Verify additional alignment APIs used by libraries.
 * Logic: For powers of two 8 through 8192, test aligned_alloc with matching size and 137
 * bytes and memalign with 137 bytes.
 * Expected result: All allocations satisfy alignment, usable size, data and free checks.
 * Nonmultiple size acceptance is target-glibc behavior.
 */
static void testAlignedAllocations(void)
{
    for (size_t alignment = 8; alignment <= 8192; alignment *= 2) {

        checkAllocation(aligned_alloc(alignment, alignment), alignment, alignment);

        checkAllocation(aligned_alloc(alignment, 137), alignment, 137);

        checkAllocation(memalign(alignment, 137), alignment, 137);
    }

    puts("aligned_alloc and memalign: PASS");
}

/*
 * Purpose: Verify valloc and pvalloc page alignment and rounding.
 * Logic: Read page size; allocate valloc(137), pvalloc(page+1) and pvalloc(0).
 * Expected result: Addresses are page aligned and usable size covers 137, two pages and one
 * page respectively; data/free checks pass.
 */
static void testPageAllocations(void)
{
    long page = sysconf(_SC_PAGESIZE);

    assert(page > 0);

    size_t pageSize = (size_t)page;

    checkAllocation(valloc(137), pageSize, 137);

    checkAllocation(pvalloc(pageSize + 1), pageSize, pageSize * 2);

    checkAllocation(pvalloc(0), pageSize, pageSize);

    puts("Page-aligned allocation: PASS");
    puts("Page-size rounding: PASS");
}

/*
 * Purpose: Check usable-size queries against requested sizes.
 * Logic: Query NULL, then allocate each size 1 through 256 and inspect malloc_usable_size.
 * Expected result: NULL returns zero and every live allocation reports at least its
 * request.
 */
static void testUsableSize(void)
{
    assert(malloc_usable_size(NULL) == 0);

    for (size_t size = 1; size <= 256; size++) {
        void *ptr = malloc(size);

        assert(ptr != NULL);
        assert(malloc_usable_size(ptr) >= size);

        free(ptr);
    }

    puts("malloc_usable_size: PASS");
}

/*
 * Purpose: Check native glibc reallocarray with the replacement allocator.
 * Logic: Allocate 64 bytes via calloc, fill, grow to 256 using reallocarray and request
 * SIZE_MAX times two.
 * Expected result: Growth preserves data, overflow returns NULL with ENOMEM, and old data
 * remains valid and freeable.
 */
static void testReallocarray(void)
{
    unsigned char *ptr = calloc(8, 8);

    assert(ptr != NULL);

    memset(ptr, 0xCD, 64);

    unsigned char *grown = reallocarray(ptr, 32, 8);

    assert(grown != NULL);

    for (size_t index = 0; index < 64; index++) {
        assert(grown[index] == 0xCD);
    }

    volatile size_t huge = SIZE_MAX;

    errno = 0;

    assert(reallocarray(grown, huge, 2) == NULL);
    assert(errno == ENOMEM);

    for (size_t index = 0; index < 64; index++) {
        assert(grown[index] == 0xCD);
    }

    free(grown);

    puts("Native glibc reallocarray compatibility: PASS");
    puts("Reallocarray overflow protection: PASS");
    puts("Failed reallocarray preserves data: PASS");
}

/*
 * Purpose: Check error codes for invalid alignment and oversize requests.
 * Logic: Use alignment 24 with aligned_alloc/memalign, then SIZE_MAX with aligned_alloc,
 * valloc and pvalloc.
 * Expected result: Invalid alignments fail with EINVAL and oversized requests with ENOMEM.
 */
static void testInvalidRequests(void)
{
    volatile size_t huge = SIZE_MAX;
    volatile size_t invalidAlignment = 24;

    errno = 0;
    assert(aligned_alloc(invalidAlignment, 128) == NULL);
    assert(errno == EINVAL);

    errno = 0;
    assert(memalign(invalidAlignment, 128) == NULL);
    assert(errno == EINVAL);

    errno = 0;
    assert(aligned_alloc(64, huge) == NULL);
    assert(errno == ENOMEM);

    errno = 0;
    assert(valloc(huge) == NULL);
    assert(errno == ENOMEM);

    errno = 0;
    assert(pvalloc(huge) == NULL);
    assert(errno == ENOMEM);

    puts("Invalid alignment and oversized requests: PASS");
}

/*
 * Purpose: Verify sized deallocation accepts allocations from ordinary and aligned paths.
 * Logic: Resolve free_sized and free_aligned_sized; free 128-byte malloc and aligned_alloc
 * objects with the correct size/alignment and preset errno.
 * Expected result: Both calls return normally and preserve errno.
 */
static void testSizedFree(void)
{
    typedef void (*SizedFree)(void *, size_t);

    typedef void (*AlignedSizedFree)(void *, size_t, size_t);

    SizedFree sizedFree = (SizedFree)dlsym(RTLD_DEFAULT, "free_sized");

    AlignedSizedFree alignedSizedFree = (AlignedSizedFree)dlsym(RTLD_DEFAULT, "free_aligned_sized");

    assert(sizedFree != NULL);
    assert(alignedSizedFree != NULL);

    void *ptr = malloc(128);

    assert(ptr != NULL);

    errno = EBUSY;

    sizedFree(ptr, 128);

    assert(errno == EBUSY);

    ptr = aligned_alloc(64, 128);

    assert(ptr != NULL);

    errno = EINVAL;

    alignedSizedFree(ptr, 64, 128);

    assert(errno == EINVAL);

    puts("C23 sized deallocation: PASS");
    puts("Errno preservation: PASS");
}

int main(void)
{
    testInterposition();
    testAlignedAllocations();
    testPageAllocations();
    testUsableSize();
    testReallocarray();
    testInvalidRequests();
    testSizedFree();

    puts("All extended libc tests passed");

    return 0;
}
