// Runtime half of the 32-bit pointers of the 64-bit builds (tools/ptr32).
//
// A 64-bit shared library cannot ask the dynamic linker for 32-bit addresses. So tools/ptr32 stores
// each pointer of the game's static data as "target minus own address", which the static linker can
// resolve, and lists where they are in the section ctr_ptr32. This constructor adds the address back.

#include <platform/native_lowmem.h>

#include <stdio.h>
#include <stdlib.h>

extern const int32_t __start_ctr_ptr32[] __attribute__((visibility("hidden")));
extern const int32_t __stop_ctr_ptr32[] __attribute__((visibility("hidden")));

__attribute__((constructor(101))) static void NativePtr32_Relocate(void)
{
	const int32_t *entry = __start_ctr_ptr32;
	const int32_t *end = __stop_ctr_ptr32;

	// The slots are outside the (constant) table. Without hiding where `entry` comes from, the
	// compiler takes every store below for a write to a constant and removes the whole loop.
	__asm__("" : "+r"(entry), "+r"(end));

	for (; entry != end; entry++)
	{
		uint32_t *slot = (uint32_t *)((char *)entry + *entry);
		*slot = (uint32_t)((uintptr_t)slot + (uintptr_t)(intptr_t)(int32_t)*slot);
	}
}

// Called by code built with `ptr32_ir.py --checked` wherever a full pointer becomes a game pointer.
__attribute__((visibility("default"))) void ctr_ptr32_check(const void *p)
{
	if (!NativeLowmem_Contains(p, 0))
	{
		fprintf(stderr, "[CTR Native] pointer %p does not fit in a 32-bit game pointer (called from %p)\n", p, __builtin_return_address(0));
		abort();
	}
}
