#include "Hmm.h"
#include "hmmInternal.h"

#include <errno.h>
#include <pthread.h>

static pthread_mutex_t heapMutex = PTHREAD_MUTEX_INITIALIZER;

static void lockHeap(void)
{
    if (pthread_mutex_lock(&heapMutex) != 0) {
        static const char message[] = "HMM: failed to lock heap mutex\n";

        reportHeapError(message, sizeof(message) - 1);
    }
}

static void unlockHeap(void)
{
    if (pthread_mutex_unlock(&heapMutex) != 0) {
        static const char message[] = "HMM: failed to unlock heap mutex\n";

        reportHeapError(message, sizeof(message) - 1);
    }
}

void *HmmAlloc(size_t size)
{
    lockHeap();

    void *result = allocUnlocked(size);

    unlockHeap();

    return result;
}

void HmmFree(void *ptr)
{
    if (ptr == NULL) {
        return;
    }

    int savedErrno = errno;

    lockHeap();

    freeUnlocked(ptr);

    unlockHeap();

    errno = savedErrno;
}

void *hmmCalloc(size_t nmemb, size_t size)
{
    lockHeap();

    void *result = callocUnlocked(nmemb, size);

    unlockHeap();

    return result;
}

void *hmmReAlloc(void *ptr, size_t size)
{
    lockHeap();

    void *result = reallocUnlocked(ptr, size);

    unlockHeap();

    return result;
}

size_t hmmSize(void *ptr)
{
    lockHeap();

    size_t result = sizeUnlocked(ptr);

    unlockHeap();

    return result;
}

void *allocateAligned(size_t alignment, size_t size)
{
    lockHeap();

    void *result = alignedAllocUnlocked(alignment, size);

    unlockHeap();

    return result;
}
