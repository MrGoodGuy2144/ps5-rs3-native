// SPDX-License-Identifier: GPL-3.0-or-later
/* System functions of the console that the public SDK has no prototypes for. */
#pragma once
#include <stddef.h>
#include <stdint.h>
int32_t sceKernelMprotect(const void* address, size_t size, int protection);
int32_t sceKernelMunmap(void* address, size_t size);
int32_t sceKernelAllocateDirectMemory(int64_t start, int64_t end, size_t size, size_t align, int type, int64_t* physical);
int32_t sceKernelReleaseDirectMemory(int64_t start, size_t size);
int32_t sceKernelMapDirectMemory(void** address, size_t size, int protection, int flags, int64_t physical, size_t align);
int64_t sceKernelGetDirectMemorySize(void);
int32_t sceKernelAvailableDirectMemorySize(int64_t start, int64_t end, size_t align, int64_t* physical, size_t* size);
int32_t sceKernelAvailableFlexibleMemorySize(size_t* size);
int32_t sceKernelReserveVirtualRange(void** address, size_t size, int flags, size_t align);
int32_t sceKernelSendNotificationRequest(uint32_t device, void* request, size_t size, int blocking);
int sceKernelDebugOutText(int channel, const char* text);
int sceSystemServiceHideSplashScreen(void);
int sceSystemServiceLoadExec(const char* path, const char* const* argv);
