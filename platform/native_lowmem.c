// Memory below 2 GiB for the 64-bit builds. See include/platform/native_lowmem.h.

#define _GNU_SOURCE
#include <platform/native_lowmem.h>

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

// 2 MiB keeps clear of every page size and of the linker's own alignment.
#define NATIVE_LOWMEM_ALIGN      0x200000u
// Small numbers stay invalid as pointers, like on the console.
#define NATIVE_LOWMEM_FIRST      0x10000000u
#define NATIVE_LOWMEM_FIRST_LAST_RESORT 0x400000u

static void *NativeLowmem_TryMap(uintptr_t address, size_t size)
{
	// Old kernels ignore MAP_FIXED_NOREPLACE and take the address as a hint: check what came back.
	void *p = mmap((void *)address, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);

	if (p == MAP_FAILED)
	{
		return NULL;
	}
	if ((uintptr_t)p != address)
	{
		munmap(p, size);
		return NULL;
	}
	return p;
}

// First hole of the address space that fits, scanning /proc/self/maps from `first`.
static void *NativeLowmem_ReserveFrom(uintptr_t first, size_t size)
{
	uintptr_t candidate = first;
	char line[512];
	FILE *maps = fopen("/proc/self/maps", "re");

	if (maps == NULL)
	{
		return NULL;
	}
	while (candidate + size <= NATIVE_LOWMEM_LIMIT)
	{
		unsigned long start = NATIVE_LOWMEM_LIMIT;
		unsigned long end = NATIVE_LOWMEM_LIMIT;

		if ((fgets(line, sizeof(line), maps) != NULL) && (sscanf(line, "%lx-%lx", &start, &end) != 2))
		{
			continue; // rest of a very long path
		}
		if ((start >= candidate) && (start - candidate >= size))
		{
			void *p = NativeLowmem_TryMap(candidate, size);
			if (p != NULL)
			{
				fclose(maps);
				return p;
			}
		}
		if (start >= NATIVE_LOWMEM_LIMIT)
		{
			break;
		}
		if (end > candidate)
		{
			candidate = (end + NATIVE_LOWMEM_ALIGN - 1) & ~(uintptr_t)(NATIVE_LOWMEM_ALIGN - 1);
		}
	}
	fclose(maps);
	return NULL;
}

void *NativeLowmem_Reserve(size_t size)
{
	void *p;

	size = (size + NATIVE_LOWMEM_ALIGN - 1) & ~(size_t)(NATIVE_LOWMEM_ALIGN - 1);
	if ((size == 0) || (size >= NATIVE_LOWMEM_LIMIT))
	{
		return NULL;
	}
	// Another thread may take the hole between the scan and mmap: look again.
	for (int attempt = 0; attempt < 8; attempt++)
	{
		p = NativeLowmem_ReserveFrom(NATIVE_LOWMEM_FIRST, size);
		if (p == NULL)
		{
			p = NativeLowmem_ReserveFrom(NATIVE_LOWMEM_FIRST_LAST_RESORT, size);
		}
		if (p != NULL)
		{
			return p;
		}
	}
	return NULL;
}

struct NativeLowmemCall
{
	NativeLowmemMain entry;
	int argc;
	char **argv;
	int result;
};

static void *NativeLowmem_Thread(void *arg)
{
	struct NativeLowmemCall *call = (struct NativeLowmemCall *)arg;

	call->result = call->entry(call->argc, call->argv);
	return NULL;
}

int NativeLowmem_Run(NativeLowmemMain entry, int argc, char **argv, size_t stackSize, int *result)
{
	struct NativeLowmemCall call = {entry, argc, argv, 1};
	size_t guard = 0x10000;
	pthread_attr_t attr;
	pthread_t thread;
	int ok;
	char *stack;

	stackSize = (stackSize + NATIVE_LOWMEM_ALIGN - 1) & ~(size_t)(NATIVE_LOWMEM_ALIGN - 1);
	stack = (char *)NativeLowmem_Reserve(stackSize);
	if (stack == NULL)
	{
		return 0;
	}

	// The lowest pages stay PROT_NONE: an overflow faults instead of running into other memory.
	ok = (mprotect(stack + guard, stackSize - guard, PROT_READ | PROT_WRITE) == 0) && (pthread_attr_init(&attr) == 0);
	if (ok)
	{
		ok = (pthread_attr_setstack(&attr, stack + guard, stackSize - guard) == 0) &&
		     (pthread_create(&thread, &attr, NativeLowmem_Thread, &call) == 0);
		pthread_attr_destroy(&attr);
	}
	if (ok)
	{
		pthread_join(thread, NULL);
		*result = call.result;
	}
	munmap(stack, stackSize);
	return ok;
}
