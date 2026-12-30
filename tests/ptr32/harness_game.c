// The whole game (main.c) for the headless comparison of tests/ptr32/run.py: same unity build as the
// real one, plus a dump of every memory region the game owns.
#include "main.c"

struct HarnessRegion
{
	u32 kind;
	u32 address;
	u32 size;
};

// Written for compare.py: "CTRH", region count, {kind, address, size}..., then the bytes of each one.
__attribute__((visibility("default"))) int Harness_Dump(const char *path);
int Harness_Dump(const char *path)
{
	local_persist const u32 kinds[] = {
	    NATIVE_CHECKPOINT_REGION_RDATA, NATIVE_CHECKPOINT_REGION_DATA, NATIVE_CHECKPOINT_REGION_SDATA, NATIVE_CHECKPOINT_REGION_R230,
	    NATIVE_CHECKPOINT_REGION_D230,  NATIVE_CHECKPOINT_REGION_V230, NATIVE_CHECKPOINT_REGION_R231,  NATIVE_CHECKPOINT_REGION_D231,
	    NATIVE_CHECKPOINT_REGION_R232,  NATIVE_CHECKPOINT_REGION_D232, NATIVE_CHECKPOINT_REGION_R233,  NATIVE_CHECKPOINT_REGION_D233,
	    NATIVE_CHECKPOINT_REGION_GAR3,  NATIVE_CHECKPOINT_REGION_CRD3, NATIVE_CHECKPOINT_REGION_MPAK,  NATIVE_CHECKPOINT_REGION_SCRP,
	};
	struct HarnessRegion regions[len(kinds) + 2];
	u32 count = len(regions);
	FILE *f = fopen(path, "wb");

	if (f == NULL)
	{
		return 0;
	}
	for (u32 i = 0; i < len(kinds); i++)
	{
		regions[i].kind = kinds[i];
		regions[i].address = (u32)(uintptr_t)NativeCheckpoint_GetRegionPtr(kinds[i]);
		regions[i].size = (u32)NativeCheckpoint_GetRegionSize(kinds[i]);
	}
	regions[len(kinds)].kind = NATIVE_CHECKPOINT_FOURCC('V', 'R', 'A', 'M');
	regions[len(kinds)].address = (u32)(uintptr_t)&s_vram.cpuPixels[0];
	regions[len(kinds)].size = sizeof(s_vram.cpuPixels);

	// Only where the game's stack is: retail code parks addresses of locals in the scratchpad.
	regions[len(kinds) + 1].kind = NATIVE_CHECKPOINT_FOURCC('S', 'T', 'A', 'K');
	regions[len(kinds) + 1].address = (u32)(uintptr_t)&regions[0];
	regions[len(kinds) + 1].size = 0;

	fwrite("CTRH", 1, 4, f);
	fwrite(&count, 4, 1, f);
	fwrite(regions, sizeof(regions[0]), count, f);
	for (u32 i = 0; i < count; i++)
	{
		fwrite((const void *)(uintptr_t)regions[i].address, 1, regions[i].size, f);
	}
	return fclose(f) == 0;
}

__attribute__((visibility("default"))) int Harness_LoadingStage(void);
int Harness_LoadingStage(void)
{
	return sdata->Loading.stage;
}

// Loads another level instead of the Naughty Dog crate: HARNESS_LEVEL=LEVEL[,MODE1 bits to add]
__attribute__((visibility("default"))) void Harness_SetLevel(int level, unsigned mode);
void Harness_SetLevel(int level, unsigned mode)
{
	if (sdata->mainGameState == 0)
	{
		sdata->gGT->levelID = level;
		sdata->gGT->gameMode1 |= mode;
		sdata->gGT->prevLEV = MAIN_MENU_LEVEL; // the hub looks for the warp pad of any other level
	}
}

// Position (24.8), speed and item of the player, 0 when there is none.
__attribute__((visibility("default"))) int Harness_Player(int out[5]);
int Harness_Player(int out[5])
{
	struct Driver *d = sdata->gGT->drivers[0];

	if ((d == NULL) || ((sdata->gGT->gameMode1 & LOADING) != 0))
	{
		return 0;
	}
	out[0] = d->posCurr.x;
	out[1] = d->posCurr.y;
	out[2] = d->posCurr.z;
	out[3] = d->speedApprox;
	out[4] = d->heldItemID;
	return 1;
}
