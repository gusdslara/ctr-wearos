#ifndef PLATFORM_NATIVE_LOWMEM_H
#define PLATFORM_NATIVE_LOWMEM_H

// 64-bit builds only (docs/MEMORY_MODEL.md, "64-bit builds"): the game keeps 32-bit pointers, so its
// code, globals and stack must sit below NATIVE_LOWMEM_LIMIT. Under 2 GiB it does not matter whether
// retail code widens an address as signed or unsigned.

#include <stddef.h>
#include <stdint.h>

#define NATIVE_LOWMEM_LIMIT 0x80000000u

typedef int (*NativeLowmemMain)(int argc, char **argv);

// Address of a free, PROT_NONE mapping of `size` bytes below NATIVE_LOWMEM_LIMIT, or NULL.
void *NativeLowmem_Reserve(size_t size);

// Runs entry(argc, argv) on a thread whose stack is below NATIVE_LOWMEM_LIMIT and waits for it.
// Returns 0 when the thread could not be created.
int NativeLowmem_Run(NativeLowmemMain entry, int argc, char **argv, size_t stackSize, int *result);

static inline int NativeLowmem_Contains(const void *p, size_t size)
{
	return ((uintptr_t)p < NATIVE_LOWMEM_LIMIT) && (size <= NATIVE_LOWMEM_LIMIT - (uintptr_t)p);
}

#endif
