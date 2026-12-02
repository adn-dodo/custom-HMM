#include "hmmInternal.h"
#include <stddef.h>
#include <stdint.h>
#include <errno.h>
/*
    File : heapWrappers.c
    Desc : Wrappers for all the needed functions in the heap functions family
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "Hmm.h"

void *malloc(size_t size)
{
    if (size > (size_t)PTRDIFF_MAX) {
        errno = ENOMEM;
        return NULL;
    }

    void *result = HmmAlloc(size == 0 ? 1 : size);

    if (result == NULL) {
        errno = ENOMEM;
    }

    return result;
}

void free(void *ptr)
{
    int savedErrno = errno;

    HmmFree(ptr);

    errno = savedErrno;
}

void *calloc(size_t nmemb, size_t size)
{
    if (size != 0 && nmemb > (size_t)PTRDIFF_MAX / size) {
        errno = ENOMEM;
        return NULL;
    }

    void *result;

    if (nmemb == 0 || size == 0) {
        result = hmmCalloc(1, 1);
    } else {
        result = hmmCalloc(nmemb, size);
    }

    if (result == NULL) {
        errno = ENOMEM;
    }

    return result;
}

void *realloc(void *ptr, size_t size)
{
    if (size > (size_t)PTRDIFF_MAX) {
        errno = ENOMEM;
        return NULL;
    }

    if (ptr == NULL && size == 0) {
        size = 1;
    }

    if (ptr != NULL && size == 0) {
        HmmFree(ptr);
        return NULL;
    }

    void *result = hmmReAlloc(ptr, size);

    if (result == NULL) {
        errno = ENOMEM;
    }

    return result;
}

int posix_memalign(void **memptr, size_t alignment, size_t size)
{
    if (alignment < sizeof(void *) || alignment % sizeof(void *) != 0 ||
        (alignment & (alignment - 1)) != 0) {
        return EINVAL;
    }

    if (size > (size_t)PTRDIFF_MAX) {
        return ENOMEM;
    }

    int savedErrno = errno;

    void *result = allocateAligned(alignment, size == 0 ? 1 : size);

    errno = savedErrno;

    if (result == NULL) {
        return ENOMEM;
    }

    *memptr = result;

    return 0;
}
