/*
 * ctr_disc_prepare: checks a Crash Team Racing (NTSC-U) disc image and writes the raw
 * ctr-u.bin the game streams from. Host tool of ./build-with-rom.sh; no SDL, no game data.
 *
 *   ctr_disc_prepare check <image>             raw .bin/.img/.iso
 *   ctr_disc_prepare track <image.cue>         prints the file name of the first data track
 *   ctr_disc_prepare convert <image> <out>     raw image or .chd -> <out> (written to <out>.part,
 *                                              checked, then renamed)
 *
 * Same contract as the importers in the apps: raw MODE2/2352 sectors, ISO9660 PVD at LBA 16 and
 * boot file SCUS_944.26. Exit: 0 ok, 1 refused (reason on stderr), 2 usage.
 */
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/types.h>

#include <libchdr/chd.h>

#define SECTOR      2352
#define DATA_OFFSET 24
#define DATA_SIZE   2048
#define PVD_LBA     16
#define BOOT_EXE    "SCUS_944.26"

static int fail(const char *message)
{
	fprintf(stderr, "%s\n", message);
	return 1;
}

static uint32_t le32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int read_at(FILE *f, int64_t offset, void *dst, size_t size)
{
	return fseeko(f, (off_t)offset, SEEK_SET) == 0 && fread(dst, 1, size, f) == size;
}

static int read_data(FILE *f, uint32_t lba, uint8_t *dst)
{
	return read_at(f, (int64_t)lba * SECTOR + DATA_OFFSET, dst, DATA_SIZE);
}

static int is_pvd(const uint8_t *data)
{
	return data[0] == 1 && memcmp(&data[1], "CD001", 5) == 0 && data[6] == 1;
}

static const char *find_nocase(const char *text, const char *what)
{
	size_t n = strlen(what);
	for (; *text; text++)
	{
		if (strncasecmp(text, what, n) == 0) return text;
	}
	return NULL;
}

/* Boot executable named by SYSTEM.CNF, upper-cased; empty when not found. */
static void boot_exe(FILE *f, const uint8_t *pvd, char *boot, size_t boot_size)
{
	uint8_t dir[DATA_SIZE];
	uint8_t cnf[DATA_SIZE + 1];
	uint32_t root = le32(&pvd[156 + 2]);
	uint32_t sectors = (le32(&pvd[156 + 10]) + DATA_SIZE - 1) / DATA_SIZE;

	boot[0] = 0;
	if (sectors == 0) sectors = 1;
	if (sectors > 16) sectors = 16;

	for (uint32_t s = 0; s < sectors; s++)
	{
		if (!read_data(f, root + s, dir)) return;
		for (uint32_t p = 0; p + 33 < DATA_SIZE && dir[p] != 0; p += dir[p])
		{
			uint32_t name_len = dir[p + 32];
			const char *at;
			size_t n = 0;

			if (p + 33 + name_len > DATA_SIZE || name_len < 10 || strncasecmp((const char *)&dir[p + 33], "SYSTEM.CNF", 10) != 0) continue;
			if (!read_data(f, le32(&dir[p + 2]), cnf)) return;
			cnf[DATA_SIZE] = 0;
			at = find_nocase((const char *)cnf, "BOOT");
			if (at != NULL) at = find_nocase(at, "cdrom:");
			if (at == NULL) return;
			at += 6;
			while (*at == '\\' || *at == '/') at++;
			while (n + 1 < boot_size && (isalnum((unsigned char)*at) || *at == '_' || *at == '.')) boot[n++] = (char)toupper((unsigned char)*at++);
			boot[n] = 0;
			return;
		}
	}
}

static int check(const char *path)
{
	uint8_t sector[SECTOR];
	uint8_t cooked[8];
	int64_t size;
	int raw;
	FILE *f = fopen(path, "rb");

	if (f == NULL) return fail("the file could not be read");
	fseeko(f, 0, SEEK_END);
	size = (int64_t)ftello(f);

	if (size >= (int64_t)(PVD_LBA + 1) * SECTOR && read_at(f, (int64_t)PVD_LBA * SECTOR, sector, sizeof(sector)))
	{
		raw = sector[0] == 0 && sector[11] == 0 && sector[15] == 2;
		for (int i = 1; i < 11; i++) raw = raw && sector[i] == 0xff;
		if (raw && is_pvd(&sector[DATA_OFFSET]))
		{
			char boot[32];
			if (size % SECTOR != 0)
			{
				fclose(f);
				return fail("the image is truncated: its size is not a multiple of 2352 bytes. Dump the disc again");
			}
			boot_exe(f, &sector[DATA_OFFSET], boot, sizeof(boot));
			fclose(f);
			if (strcmp(boot, BOOT_EXE) == 0) return 0;
			fprintf(stderr, "this disc is not Crash Team Racing NTSC-U (boot file %s, expected " BOOT_EXE ")\n", boot[0] ? boot : "not found");
			return 1;
		}
	}
	if (read_at(f, (int64_t)PVD_LBA * DATA_SIZE, cooked, sizeof(cooked)) && is_pvd(cooked))
	{
		fclose(f);
		return fail("this is a 2048-byte ISO: it lacks the XA audio/video sectors the game streams. "
		            "Dump the disc again as a raw .bin (MODE2/2352), .bin + .cue or .chd");
	}
	fclose(f);
	return fail("this is not a raw PlayStation disc image (MODE2/2352 sectors)");
}

/* First FILE entry of the .cue, without its folder: the track must sit next to the .cue. */
static int cue_track(const char *path)
{
	char line[1024];
	FILE *f = fopen(path, "r");

	if (f == NULL) return fail("the .cue file could not be read");
	while (fgets(line, sizeof(line), f) != NULL)
	{
		char *p = line;
		char *end;
		while (*p == ' ' || *p == '\t' || (unsigned char)*p == 0xef || (unsigned char)*p == 0xbb || (unsigned char)*p == 0xbf) p++;
		if (strncasecmp(p, "FILE", 4) != 0 || (p[4] != ' ' && p[4] != '\t')) continue;
		p += 4;
		while (*p == ' ' || *p == '\t') p++;
		if (*p == '"') end = strchr(++p, '"');
		else end = strpbrk(p, " \t\r\n");
		if (end == NULL || end == p) break;
		*end = 0;
		for (char *q = p; *q; q++)
		{
			if (*q == '/' || *q == '\\') p = q + 1;
		}
		fclose(f);
		printf("%s\n", p);
		return 0;
	}
	fclose(f);
	return fail("the .cue file does not name a data track (FILE \"...\" BINARY)");
}

static void progress(const char *what, int64_t done, int64_t total)
{
	static int last = -1;
	int pct = total > 0 ? (int)(done * 10 / total) * 10 : 0;
	if (pct != last)
	{
		last = pct;
		fprintf(stderr, "%s %d%%\n", what, pct);
	}
}

static int copy_raw(const char *in_path, FILE *out)
{
	static uint8_t buffer[1 << 20];
	int64_t total;
	int64_t done = 0;
	size_t got;
	FILE *in = fopen(in_path, "rb");

	if (in == NULL) return fail("the file could not be read");
	fseeko(in, 0, SEEK_END);
	total = (int64_t)ftello(in);
	fseeko(in, 0, SEEK_SET);
	while ((got = fread(buffer, 1, sizeof(buffer), in)) > 0)
	{
		if (fwrite(buffer, 1, got, out) != got)
		{
			fclose(in);
			return fail("could not write the prepared disc (disk full?)");
		}
		done += (int64_t)got;
		progress("copying", done, total);
	}
	fclose(in);
	return done == total ? 0 : fail("the file could not be read to the end");
}

/* First CD track as 2352-byte sectors: same logic as the app's chdconv library. */
static int convert_chd(const char *in_path, FILE *out)
{
	chd_file *chd = NULL;
	const chd_header *h;
	uint8_t *hunk = NULL;
	char meta[256];
	char type[32] = {0};
	const char *frames_text;
	uint32_t len = 0;
	uint32_t tag = 0;
	uint8_t flags = 0;
	int track = 0;
	int frames;
	int written = 0;
	int rc = 0;

	if (chd_open(in_path, CHD_OPEN_READ, NULL, &chd) != CHDERR_NONE) return fail("the CHD file could not be opened");
	h = chd_get_header(chd);
	if (h == NULL || h->unitbytes < SECTOR ||
	    (chd_get_metadata(chd, 0x43485432 /* CHT2 */, 0, meta, sizeof(meta) - 1, &len, &tag, &flags) != CHDERR_NONE &&
	     chd_get_metadata(chd, 0x43485452 /* CHTR */, 0, meta, sizeof(meta) - 1, &len, &tag, &flags) != CHDERR_NONE))
	{
		chd_close(chd);
		return fail("the CHD file is not a CD image");
	}
	meta[len < sizeof(meta) ? len : sizeof(meta) - 1] = 0;
	frames_text = strstr(meta, "FRAMES:");
	if (sscanf(meta, "TRACK:%d TYPE:%31s", &track, type) != 2 || frames_text == NULL || (frames = atoi(frames_text + 7)) <= 0)
	{
		chd_close(chd);
		return fail("the CHD file is not a CD image");
	}
	if (strstr(type, "_RAW") == NULL)
	{
		chd_close(chd);
		return fail("the CHD file does not keep raw sectors (it was made from a 2048-byte ISO)");
	}

	hunk = (uint8_t *)malloc(h->hunkbytes);
	if (hunk == NULL) rc = fail("out of memory");
	for (uint32_t i = 0; rc == 0 && i < h->totalhunks && written < frames; i++)
	{
		if (chd_read(chd, i, hunk) != CHDERR_NONE)
		{
			rc = fail("the CHD file is damaged");
			break;
		}
		for (uint32_t k = 0; k < h->hunkbytes / h->unitbytes && written < frames; k++, written++)
		{
			if (fwrite(hunk + (size_t)k * h->unitbytes, 1, SECTOR, out) != SECTOR)
			{
				rc = fail("could not write the prepared disc (disk full?)");
				break;
			}
		}
		progress("converting", written, frames);
	}
	if (rc == 0 && written < frames) rc = fail("the CHD file is truncated");
	free(hunk);
	chd_close(chd);
	return rc;
}

static int convert(const char *in_path, const char *out_path)
{
	char part[4096];
	const char *dot = strrchr(in_path, '.');
	int is_chd = dot != NULL && strcasecmp(dot, ".chd") == 0;
	FILE *out;
	int rc;

	/* No point copying 600 MB of the wrong file. */
	if (!is_chd && check(in_path) != 0) return 1;
	if (snprintf(part, sizeof(part), "%s.part", out_path) >= (int)sizeof(part)) return fail("path too long");
	out = fopen(part, "wb");
	if (out == NULL) return fail("could not create the output file");
	rc = is_chd ? convert_chd(in_path, out) : copy_raw(in_path, out);
	if (fclose(out) != 0 && rc == 0) rc = fail("could not write the prepared disc (disk full?)");
	if (rc == 0) rc = check(part);
	if (rc == 0 && rename(part, out_path) != 0) rc = fail("could not rename the prepared disc");
	if (rc != 0) remove(part);
	return rc;
}

int main(int argc, char **argv)
{
	if (argc == 3 && strcmp(argv[1], "check") == 0) return check(argv[2]);
	if (argc == 3 && strcmp(argv[1], "track") == 0) return cue_track(argv[2]);
	if (argc == 4 && strcmp(argv[1], "convert") == 0) return convert(argv[2], argv[3]);
	fprintf(stderr, "usage: %s check <image> | track <image.cue> | convert <image> <out.bin>\n", argv[0]);
	return 2;
}
