// Unit test of platform/native_lowmem.c and platform/native_ptr32.c on a 64-bit Linux.
#include <platform/native_lowmem.h>

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

static int s_failed;
#define CHECK(x) ((x) ? (void)0 : (void)(s_failed++, printf("FAILED line %d: %s\n", __LINE__, #x)))

// Two pointers stored as tools/ptr32/ptr32_asm.py stores them.
extern uint32_t g_slots[2];
extern int g_target[4];
__asm__(".data\n.p2align 2\n.globl g_target\ng_target: .long 7, 8, 9, 10\n"
        ".globl g_slots\ng_slots:\n.Lt0: .long g_target-.Lt0\n.Lt1: .long g_target+8-.Lt1\n"
        ".section ctr_ptr32,\"aR\",%progbits\n.p2align 2\n.long .Lt0-.\n.long .Lt1-.\n.text\n");

static int Game(int argc, char **argv)
{
	char local[4096];

	memset(local, argc, sizeof(local));
	CHECK(NativeLowmem_Contains(local, sizeof(local)));
	CHECK(strcmp(argv[1], "x") == 0);
	return 40 + argc;
}

int main(void)
{
	char *args[] = {(char *)"game", (char *)"x", NULL};
	size_t size = 96u << 20;
	void *blocks[64];
	int count = 0;
	int result = 0;
	char *full;

	CHECK(g_slots[0] == (uint32_t)(uintptr_t)&g_target[0]);
	CHECK(g_slots[1] == (uint32_t)(uintptr_t)&g_target[2]);

	// Holes are found around what is already mapped, until there is no room, and never overlap.
	while (count < 64 && (blocks[count] = NativeLowmem_Reserve(size)) != NULL)
	{
		CHECK(NativeLowmem_Contains(blocks[count], size));
		CHECK(mprotect(blocks[count], size, PROT_READ | PROT_WRITE) == 0);
		*(int *)blocks[count] = count;
		count++;
	}
	CHECK(count >= 10 && count < 22); // 22 * 96 MiB > 2 GiB
	for (int i = 0; i < count; i++)
	{
		CHECK(*(int *)blocks[i] == i);
	}
	CHECK(NativeLowmem_Reserve(size) == NULL);
	CHECK(NativeLowmem_Reserve(0) == NULL);
	CHECK(NativeLowmem_Reserve((size_t)3 << 30) == NULL);

	// A hole in the middle is used again.
	munmap(blocks[count / 2], size);
	full = (char *)NativeLowmem_Reserve(size);
	CHECK(full != NULL);
	munmap(full, size);

	CHECK(NativeLowmem_Run(Game, 2, args, 1u << 20, &result) == 1);
	CHECK(result == 42);
	CHECK(!NativeLowmem_Contains((void *)((uintptr_t)1 << 32), 1));
	CHECK(!NativeLowmem_Contains((void *)(uintptr_t)(NATIVE_LOWMEM_LIMIT - 4), 8));

	printf("lowmem: %s, %d blocks of 96 MiB below 2 GiB\n", s_failed ? "FAILED" : "ok", count);
	return s_failed != 0;
}
