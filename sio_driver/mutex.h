#pragma once

#define PSP_MUTEX_ATTR_FIFO 0

#ifdef __cplusplus
extern "C" {
#endif

int sceKernelCreateMutex(const char *name, unsigned int attributes, int initial_count, void *options);
int sceKernelDeleteMutex(int mutexId);
int sceKernelLockMutex(int mutexId, int count, unsigned int *timeout);
int sceKernelUnlockMutex(int mutexId, int count);

#ifdef __cplusplus
}
#endif
