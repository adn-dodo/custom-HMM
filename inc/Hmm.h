#ifndef HMM_H
#define HMM_H

#include <stddef.h>

void *HmmAlloc(size_t size);
void HmmFree(void *ptr);

void *hmmCalloc(size_t nmemb, size_t size);
void *hmmReAlloc(void *ptr, size_t reqSize);

size_t hmmSize(void *ptr);

#endif
