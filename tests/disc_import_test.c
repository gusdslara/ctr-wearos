// Tests for the desktop first-run disc importer (platform/native_disc_import.c) with synthetic
// images: no game data is involved. The fake discs only carry the PS1 sector layout, an ISO9660
// PVD, a root directory and a SYSTEM.CNF naming a boot file.

#include <SDL3/SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <macros.h>
#include <platform/native_path.h>

#define NATIVE_ASSETS_PATH_MAX     1024
#define NATIVE_ASSETS_DIR_NAME     "assets"
#define NATIVE_ASSETS_BIGFILE_PATH "BIGFILE.BIG"

// Stubs for what the unity build normally provides.
global_variable int s_nativeDiscImageAvailable;
global_variable char s_testBaseDir[NATIVE_ASSETS_PATH_MAX];

void Platform_Log(const char *fmt, ...) { (void)fmt; }
void Platform_LogError(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
}
int NativeAssets_ResolvePath(const char *rel, char *dst, size_t dstSize) { (void)rel; (void)dst; (void)dstSize; return 0; }
const char *NativeAssets_GetBaseDir(void) { return s_testBaseDir; }
int NativeAssets_SetBaseDir(NativeStr8 base) { (void)base; return 1; }

#include "platform/native_disc_import.c"

#define SECTORS 32

static int s_failures;

#define EXPECT(cond, what)                                                       \
	do                                                                           \
	{                                                                            \
		if (!(cond))                                                             \
		{                                                                        \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, what);      \
			s_failures++;                                                        \
		}                                                                        \
	} while (0)

static void PutLE32(u8 *p, u32 v)
{
	p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24);
}

// Raw MODE2/2352 image whose SYSTEM.CNF boots `boot`.
static void WriteRawDisc(const char *path, const char *boot, int extraBytes)
{
	static u8 disc[SECTORS * 2352];
	char cnf[128];
	int s;
	u8 *d;

	memset(disc, 0, sizeof(disc));
	for (s = 0; s < SECTORS; s++)
	{
		u8 *sec = &disc[s * 2352];
		memset(&sec[1], 0xff, 10);
		sec[15] = 2;
	}

	d = &disc[16 * 2352 + 24]; // PVD
	d[0] = 1; memcpy(&d[1], "CD001", 5); d[6] = 1;
	d[156] = 34; PutLE32(&d[156 + 2], 20); PutLE32(&d[156 + 10], 2048); d[156 + 25] = 2;

	d = &disc[20 * 2352 + 24]; // root directory: one entry, SYSTEM.CNF at LBA 22
	d[0] = 33 + 12 + 1; PutLE32(&d[2], 22); PutLE32(&d[10], 64); d[32] = 12; memcpy(&d[33], "SYSTEM.CNF;1", 12);

	snprintf(cnf, sizeof(cnf), "BOOT = cdrom:\\%s;1\r\nTCB = 4\r\n", boot);
	memcpy(&disc[22 * 2352 + 24], cnf, strlen(cnf));

	FILE *f = fopen(path, "wb");
	fwrite(disc, 1, sizeof(disc), f);
	for (s = 0; s < extraBytes; s++) fputc(0, f);
	fclose(f);
}

static void WriteCookedIso(const char *path)
{
	static u8 iso[SECTORS * 2048];
	memset(iso, 0, sizeof(iso));
	iso[16 * 2048] = 1; memcpy(&iso[16 * 2048 + 1], "CD001", 5); iso[16 * 2048 + 6] = 1;
	FILE *f = fopen(path, "wb");
	fwrite(iso, 1, sizeof(iso), f);
	fclose(f);
}

static void WriteText(const char *path, const char *text)
{
	FILE *f = fopen(path, "wb");
	fputs(text, f);
	fclose(f);
}

static int Exists(const char *path)
{
	return SDL_GetPathInfo(path, NULL);
}

int main(int argc, char **argv)
{
	char dir[512], base[512], p[1024], target[1024], temp[1024], err[512], boot[32];

	if (argc < 2)
	{
		fprintf(stderr, "usage: %s <scratch dir>\n", argv[0]);
		return 2;
	}
	snprintf(dir, sizeof(dir), "%s/in", argv[1]);
	snprintf(base, sizeof(base), "%s/base", argv[1]);
	SDL_CreateDirectory(dir);
	SDL_CreateDirectory(base);
	snprintf(target, sizeof(target), "%s/assets/ctr-u.bin", base);
	snprintf(temp, sizeof(temp), "%s/assets/ctr-u.bin.importing", base);

	// Validation
	snprintf(p, sizeof(p), "%s/good.bin", dir);
	WriteRawDisc(p, "SCUS_944.26", 0);
	EXPECT(NativeDiscImport_Check(p, boot, sizeof(boot)) == NATIVE_DISC_OK, "retail layout accepted");

	snprintf(p, sizeof(p), "%s/other.bin", dir);
	WriteRawDisc(p, "SLUS_005.94", 0);
	EXPECT(NativeDiscImport_Check(p, boot, sizeof(boot)) == NATIVE_DISC_WRONG_GAME, "other game refused");
	EXPECT(strcmp(boot, "SLUS_005.94") == 0, "boot file reported");

	snprintf(p, sizeof(p), "%s/odd.bin", dir);
	WriteRawDisc(p, "SCUS_944.26", 100);
	EXPECT(NativeDiscImport_Check(p, boot, sizeof(boot)) == NATIVE_DISC_NOT_PS1, "size not a multiple of 2352 refused");

	snprintf(p, sizeof(p), "%s/cooked.iso", dir);
	WriteCookedIso(p);
	EXPECT(NativeDiscImport_Check(p, boot, sizeof(boot)) == NATIVE_DISC_COOKED_ISO, "2048-byte ISO detected");

	snprintf(p, sizeof(p), "%s/junk.img", dir);
	WriteText(p, "not a disc");
	EXPECT(NativeDiscImport_Check(p, boot, sizeof(boot)) == NATIVE_DISC_NOT_PS1, "junk refused");

	snprintf(p, sizeof(p), "%s/missing.bin", dir);
	EXPECT(NativeDiscImport_Check(p, boot, sizeof(boot)) == NATIVE_DISC_UNREADABLE, "missing file reported");

	// Import: refused file leaves nothing behind
	snprintf(p, sizeof(p), "%s/other.bin", dir);
	EXPECT(!NativeDiscImport_ImportFile(p, base, err, sizeof(err)), "import of other game fails");
	EXPECT(!Exists(target) && !Exists(temp), "no ctr-u.bin or temp after refusal");

	// Import through a .cue: copies the data track to assets/ctr-u.bin, keeps the original
	snprintf(p, sizeof(p), "%s/Crash (USA).cue", dir);
	WriteText(p, "FILE \"good.bin\" BINARY\r\n  TRACK 01 MODE2/2352\r\n    INDEX 01 00:00:00\r\n");
	EXPECT(NativeDiscImport_ImportFile(p, base, err, sizeof(err)), "import via .cue");
	EXPECT(Exists(target) && !Exists(temp), "ctr-u.bin written, temp removed");
	EXPECT(NativeDiscImport_Check(target, boot, sizeof(boot)) == NATIVE_DISC_OK, "imported image valid");
	snprintf(p, sizeof(p), "%s/good.bin", dir);
	EXPECT(Exists(p), "player's original file untouched");

	// .cue pointing at a missing track
	snprintf(p, sizeof(p), "%s/broken.cue", dir);
	WriteText(p, "FILE \"nope.bin\" BINARY\n");
	EXPECT(!NativeDiscImport_ImportFile(p, base, err, sizeof(err)), "cue with missing track fails");
	EXPECT(Exists(target), "previous import kept on failure");

	// Re-import a plain .bin over the previous one
	snprintf(p, sizeof(p), "%s/good.bin", dir);
	EXPECT(NativeDiscImport_ImportFile(p, base, err, sizeof(err)), "import plain .bin");
	EXPECT(!Exists(temp), "temp removed");

	// A non-CHD file named .chd is refused cleanly
	snprintf(p, sizeof(p), "%s/fake.chd", dir);
	WriteText(p, "not a chd");
	EXPECT(!NativeDiscImport_ImportFile(p, base, err, sizeof(err)), "fake .chd refused");
	EXPECT(!Exists(temp), "temp removed after CHD failure");

	if (s_failures == 0)
	{
		printf("disc_import_test: all checks passed\n");
	}
	return s_failures == 0 ? 0 : 1;
}
