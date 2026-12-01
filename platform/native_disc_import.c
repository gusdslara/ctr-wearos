// First-run disc import for the desktop builds (Windows / Linux).
//
// "Bring your own ROM": no package ships game data. When no usable disc (or extracted
// BIGFILE.BIG override) is found, the player picks their own disc image in a native file
// dialog. It is checked like on Android (raw MODE2/2352 sectors, ISO9660 PVD, boot file
// SCUS_944.26), then copied or converted to <assets>/ctr-u.bin, which the game streams from.
// Accepted: raw .bin/.img/.iso, a .cue (its first FILE entry is used) and .chd (converted with
// libchdr). The player's original file is never touched; the only temporary file is
// <assets>/ctr-u.bin.importing, removed on success and on failure.

#if !defined(__ANDROID__)

#include <libchdr/chd.h>

#define NATIVE_DISC_IMPORT_TARGET        "ctr-u.bin"
#define NATIVE_DISC_IMPORT_TEMP          "ctr-u.bin.importing"
#define NATIVE_DISC_IMPORT_BOOT          "SCUS_944.26"
#define NATIVE_DISC_IMPORT_SECTOR        2352
#define NATIVE_DISC_IMPORT_DATA_OFFSET   24
#define NATIVE_DISC_IMPORT_DATA_SIZE     2048
#define NATIVE_DISC_IMPORT_PVD_LBA       16
#define NATIVE_DISC_IMPORT_COPY_BUFFER   (1024 * 1024)
#define NATIVE_DISC_IMPORT_PREF_ORG      "gusdslara"
#define NATIVE_DISC_IMPORT_PREF_APP      "ctr-native"

enum NativeDiscCheck
{
	NATIVE_DISC_OK = 0,
	NATIVE_DISC_UNREADABLE,
	NATIVE_DISC_COOKED_ISO,
	NATIVE_DISC_NOT_PS1,
	NATIVE_DISC_WRONG_GAME,
};

struct NativeDiscDialogState
{
	SDL_AtomicInt done;
	int failed;
	char path[NATIVE_ASSETS_PATH_MAX];
};

internal u32 NativeDiscImport_LE32(const u8 *p)
{
	return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

internal int NativeDiscImport_ReadAt(SDL_IOStream *io, Sint64 offset, void *dst, size_t size)
{
	if (SDL_SeekIO(io, offset, SDL_IO_SEEK_SET) != offset)
	{
		return 0;
	}
	return SDL_ReadIO(io, dst, size) == size;
}

internal int NativeDiscImport_ReadData(SDL_IOStream *io, u32 lba, u8 *dst)
{
	return NativeDiscImport_ReadAt(io, (Sint64)lba * NATIVE_DISC_IMPORT_SECTOR + NATIVE_DISC_IMPORT_DATA_OFFSET, dst,
	                               NATIVE_DISC_IMPORT_DATA_SIZE);
}

internal int NativeDiscImport_IsPvd(const u8 *data)
{
	return (data[0] == 1) && (memcmp(&data[1], "CD001", 5) == 0) && (data[6] == 1);
}

// Boot executable named by SYSTEM.CNF (e.g. "SCUS_944.26"), upper-cased. 0 if not found.
internal int NativeDiscImport_BootExe(SDL_IOStream *io, const u8 *pvd, char *boot, size_t bootSize)
{
	u8 dir[NATIVE_DISC_IMPORT_DATA_SIZE];
	u8 cnf[NATIVE_DISC_IMPORT_DATA_SIZE + 1];
	u32 rootLba = NativeDiscImport_LE32(&pvd[156 + 2]);
	u32 rootLen = NativeDiscImport_LE32(&pvd[156 + 10]);
	u32 sectors = (rootLen + NATIVE_DISC_IMPORT_DATA_SIZE - 1) / NATIVE_DISC_IMPORT_DATA_SIZE;
	u32 s;

	if (sectors == 0) sectors = 1;
	if (sectors > 16) sectors = 16;

	for (s = 0; s < sectors; s++)
	{
		u32 p = 0;

		if (!NativeDiscImport_ReadData(io, rootLba + s, dir))
		{
			return 0;
		}

		while (p + 33 < NATIVE_DISC_IMPORT_DATA_SIZE)
		{
			u32 len = dir[p];
			u32 nameLen;
			const char *line;
			const char *at;
			size_t n = 0;

			if (len == 0) break;
			nameLen = dir[p + 32];
			if ((p + 33 + nameLen > NATIVE_DISC_IMPORT_DATA_SIZE) || (nameLen < 10) || (SDL_strncasecmp((const char *)&dir[p + 33], "SYSTEM.CNF", 10) != 0))
			{
				p += len;
				continue;
			}

			if (!NativeDiscImport_ReadData(io, NativeDiscImport_LE32(&dir[p + 2]), cnf))
			{
				return 0;
			}
			cnf[NATIVE_DISC_IMPORT_DATA_SIZE] = 0;
			line = SDL_strcasestr((const char *)cnf, "BOOT");
			if (line == NULL) return 0;
			at = SDL_strcasestr(line, "cdrom:");
			if (at == NULL) return 0;
			at += 6;
			while ((*at == '\\') || (*at == '/')) at++;
			while ((n + 1 < bootSize) && (SDL_isalnum((unsigned char)*at) || (*at == '_') || (*at == '.')))
			{
				boot[n++] = (char)SDL_toupper((unsigned char)*at++);
			}
			boot[n] = 0;
			return n > 0;
		}
	}

	return 0;
}

// Same contract as the Android importers: raw MODE2/2352 image, ISO9660 PVD at LBA 16,
// boot file SCUS_944.26 (Crash Team Racing NTSC-U).
internal enum NativeDiscCheck NativeDiscImport_Check(const char *path, char *boot, size_t bootSize)
{
	u8 sector[NATIVE_DISC_IMPORT_SECTOR];
	u8 cooked[8];
	SDL_IOStream *io;
	Sint64 size;
	enum NativeDiscCheck result = NATIVE_DISC_NOT_PS1;
	int i;
	int sync = 1;

	boot[0] = 0;
	io = SDL_IOFromFile(path, "rb");
	if (io == NULL)
	{
		return NATIVE_DISC_UNREADABLE;
	}

	size = SDL_GetIOSize(io);
	if ((size >= (Sint64)(NATIVE_DISC_IMPORT_PVD_LBA + 1) * NATIVE_DISC_IMPORT_SECTOR) &&
	    NativeDiscImport_ReadAt(io, (Sint64)NATIVE_DISC_IMPORT_PVD_LBA * NATIVE_DISC_IMPORT_SECTOR, sector, sizeof(sector)))
	{
		sync = (sector[0] == 0) && (sector[11] == 0) && (sector[15] == 2);
		for (i = 1; (i < 11) && sync; i++)
		{
			sync = sector[i] == 0xff;
		}
		if (sync && ((size % NATIVE_DISC_IMPORT_SECTOR) == 0) && NativeDiscImport_IsPvd(&sector[NATIVE_DISC_IMPORT_DATA_OFFSET]))
		{
			result = NativeDiscImport_BootExe(io, &sector[NATIVE_DISC_IMPORT_DATA_OFFSET], boot, bootSize) &&
			                 (SDL_strcmp(boot, NATIVE_DISC_IMPORT_BOOT) == 0)
			             ? NATIVE_DISC_OK
			             : NATIVE_DISC_WRONG_GAME;
			SDL_CloseIO(io);
			return result;
		}
	}

	// A cooked 2048-byte image has the PVD right at 16 * 2048: it lacks the XA audio/video sectors.
	if (NativeDiscImport_ReadAt(io, (Sint64)NATIVE_DISC_IMPORT_PVD_LBA * NATIVE_DISC_IMPORT_DATA_SIZE, cooked, sizeof(cooked)) &&
	    NativeDiscImport_IsPvd(cooked))
	{
		result = NATIVE_DISC_COOKED_ISO;
	}

	SDL_CloseIO(io);
	return result;
}

internal const char *NativeDiscImport_Extension(const char *path)
{
	const char *dot = SDL_strrchr(path, '.');
	const char *slash = SDL_strrchr(path, '/');
	const char *backslash = SDL_strrchr(path, '\\');

	if ((dot == NULL) || ((slash != NULL) && (dot < slash)) || ((backslash != NULL) && (dot < backslash)))
	{
		return "";
	}
	return dot + 1;
}

// First FILE "x.bin" BINARY entry of a .cue, resolved next to the .cue. 0 if none.
internal int NativeDiscImport_CueDataTrack(const char *cuePath, char *dst, size_t dstSize)
{
	size_t cueSize = 0;
	char *text = (char *)SDL_LoadFile(cuePath, &cueSize);
	char *line;
	char *save = NULL;
	int found = 0;

	if (text == NULL)
	{
		return 0;
	}

	for (line = SDL_strtok_r(text, "\r\n", &save); line != NULL; line = SDL_strtok_r(NULL, "\r\n", &save))
	{
		char *p = line;
		char *name;
		char *end;
		const char *slashA;
		const char *slashB;
		const char *sep;
		size_t dirLen;

		while ((*p == ' ') || (*p == '\t')) p++;
		if (SDL_strncasecmp(p, "FILE", 4) != 0 || ((p[4] != ' ') && (p[4] != '\t'))) continue;
		p += 4;
		while ((*p == ' ') || (*p == '\t')) p++;
		if (*p == '"')
		{
			name = ++p;
			end = SDL_strchr(p, '"');
		}
		else
		{
			name = p;
			end = SDL_strpbrk(p, " \t");
		}
		if ((end == NULL) || (end == name)) break;
		*end = 0;

		// Only the file name: the .bin must sit next to the .cue.
		slashA = SDL_strrchr(name, '/');
		slashB = SDL_strrchr(name, '\\');
		sep = (slashA > slashB) ? slashA : slashB;
		if (sep != NULL) name = (char *)sep + 1;

		slashA = SDL_strrchr(cuePath, '/');
		slashB = SDL_strrchr(cuePath, '\\');
		sep = (slashA > slashB) ? slashA : slashB;
		dirLen = (sep != NULL) ? (size_t)(sep - cuePath + 1) : 0;
		found = SDL_snprintf(dst, dstSize, "%.*s%s", (int)dirLen, cuePath, name) < (int)dstSize;
		break;
	}

	SDL_free(text);
	return found;
}

internal int NativeDiscImport_CopyFile(const char *src, const char *dst)
{
	SDL_IOStream *in = SDL_IOFromFile(src, "rb");
	SDL_IOStream *out;
	u8 *buffer;
	Sint64 total;
	Sint64 copied = 0;
	int lastDecile = -1;
	int ok = 1;

	if (in == NULL)
	{
		return 0;
	}
	out = SDL_IOFromFile(dst, "wb");
	buffer = (u8 *)SDL_malloc(NATIVE_DISC_IMPORT_COPY_BUFFER);
	if ((out == NULL) || (buffer == NULL))
	{
		if (out) SDL_CloseIO(out);
		SDL_CloseIO(in);
		SDL_free(buffer);
		return 0;
	}

	total = SDL_GetIOSize(in);
	for (;;)
	{
		size_t got = SDL_ReadIO(in, buffer, NATIVE_DISC_IMPORT_COPY_BUFFER);
		if (got == 0)
		{
			ok = SDL_GetIOStatus(in) == SDL_IO_STATUS_EOF;
			break;
		}
		if (SDL_WriteIO(out, buffer, got) != got)
		{
			ok = 0;
			break;
		}
		copied += (Sint64)got;
		if (total > 0)
		{
			int decile = (int)(copied * 10 / total);
			if (decile != lastDecile)
			{
				lastDecile = decile;
				Platform_Log("[CTR Native] Copying disc image... %d%%\n", decile * 10);
			}
		}
	}

	SDL_free(buffer);
	SDL_CloseIO(in);
	if (!SDL_CloseIO(out)) ok = 0;
	return ok;
}

// .chd -> raw .bin: first CD track as 2352-byte sectors (same logic as the Android chdconv library).
internal int NativeDiscImport_ChdToBin(const char *chdPath, const char *binPath, char *err, size_t errSize)
{
	chd_file *chd = NULL;
	const chd_header *h;
	FILE *out = NULL;
	u8 *hunk = NULL;
	char meta[256];
	char type[32] = {0};
	u32 metaLen = 0;
	u32 tag = 0;
	u8 flags = 0;
	int track = 0;
	int frames = 0;
	int written = 0;
	int lastDecile = -1;
	int ok = 0;
	u32 i;

	if (chd_open(chdPath, CHD_OPEN_READ, NULL, &chd) != CHDERR_NONE)
	{
		SDL_snprintf(err, errSize, "The CHD file could not be opened.");
		return 0;
	}

	h = chd_get_header(chd);
	if ((h == NULL) || (h->unitbytes < NATIVE_DISC_IMPORT_SECTOR) ||
	    ((chd_get_metadata(chd, 0x43485432 /* CHT2 */, 0, meta, sizeof(meta) - 1, &metaLen, &tag, &flags) != CHDERR_NONE) &&
	     (chd_get_metadata(chd, 0x43485452 /* CHTR */, 0, meta, sizeof(meta) - 1, &metaLen, &tag, &flags) != CHDERR_NONE)))
	{
		SDL_snprintf(err, errSize, "The CHD file is not a CD image.");
		goto done;
	}
	meta[(metaLen < sizeof(meta)) ? metaLen : sizeof(meta) - 1] = 0;
	if ((SDL_sscanf(meta, "TRACK:%d TYPE:%31s", &track, type) != 2) || (SDL_strstr(meta, "FRAMES:") == NULL))
	{
		SDL_snprintf(err, errSize, "The CHD file is not a CD image.");
		goto done;
	}
	frames = SDL_atoi(SDL_strstr(meta, "FRAMES:") + 7);
	if ((frames <= 0) || (SDL_strstr(type, "_RAW") == NULL))
	{
		SDL_snprintf(err, errSize, "The CHD file does not keep raw sectors (it was made from a 2048-byte ISO).");
		goto done;
	}

	out = fopen(binPath, "wb");
	hunk = (u8 *)malloc(h->hunkbytes);
	if ((out == NULL) || (hunk == NULL))
	{
		SDL_snprintf(err, errSize, "Could not write the converted disc image.");
		goto done;
	}

	for (i = 0; (i < h->totalhunks) && (written < frames); i++)
	{
		u32 perHunk = h->hunkbytes / h->unitbytes;
		u32 f;
		int decile;

		if (chd_read(chd, i, hunk) != CHDERR_NONE)
		{
			SDL_snprintf(err, errSize, "The CHD file is damaged.");
			goto done;
		}
		for (f = 0; (f < perHunk) && (written < frames); f++, written++)
		{
			if (fwrite(hunk + (size_t)f * h->unitbytes, 1, NATIVE_DISC_IMPORT_SECTOR, out) != NATIVE_DISC_IMPORT_SECTOR)
			{
				SDL_snprintf(err, errSize, "Could not write the converted disc image (disk full?).");
				goto done;
			}
		}
		decile = (int)((long long)written * 10 / frames);
		if (decile != lastDecile)
		{
			lastDecile = decile;
			Platform_Log("[CTR Native] Converting CHD... %d%%\n", decile * 10);
		}
	}
	ok = written >= frames;
	if (!ok) SDL_snprintf(err, errSize, "The CHD file is truncated.");

done:
	if (out != NULL && fclose(out) != 0 && ok)
	{
		SDL_snprintf(err, errSize, "Could not write the converted disc image (disk full?).");
		ok = 0;
	}
	free(hunk);
	if (chd != NULL) chd_close(chd);
	return ok;
}

internal void NativeDiscImport_CheckMessage(enum NativeDiscCheck check, const char *boot, char *msg, size_t msgSize)
{
	switch (check)
	{
	case NATIVE_DISC_OK:
		msg[0] = 0;
		break;
	case NATIVE_DISC_UNREADABLE:
		SDL_snprintf(msg, msgSize, "The selected file could not be read.");
		break;
	case NATIVE_DISC_COOKED_ISO:
		SDL_snprintf(msg, msgSize,
		             "This is a 2048-byte ISO. It lacks the XA audio/video sectors the game streams.\n"
		             "Dump the disc again as a raw BIN (MODE2/2352), or use a .bin + .cue or .chd.");
		break;
	case NATIVE_DISC_NOT_PS1:
		SDL_snprintf(msg, msgSize, "This is not a raw PlayStation disc image (MODE2/2352 sectors).");
		break;
	case NATIVE_DISC_WRONG_GAME:
		SDL_snprintf(msg, msgSize,
		             "This disc is not Crash Team Racing NTSC-U (boot file %s, expected " NATIVE_DISC_IMPORT_BOOT ").",
		             boot[0] ? boot : "not found");
		break;
	}
}

// Directory that will hold ctr-u.bin: <base>/assets. Returns 1 if it exists or was created.
internal int NativeDiscImport_AssetsDirFor(const char *base, char *dst, size_t dstSize)
{
	if (!NativePath_Join(dst, dstSize, NativeStr8_FromCString(base), NATIVE_STR8_LIT(NATIVE_ASSETS_DIR_NAME)))
	{
		return 0;
	}
	return SDL_CreateDirectory(dst);
}

internal int NativeDiscImport_ProbeWritable(const char *dir)
{
	char probe[NATIVE_ASSETS_PATH_MAX];
	SDL_IOStream *io;

	if (!NativePath_Join(probe, sizeof(probe), NativeStr8_FromCString(dir), NATIVE_STR8_LIT(NATIVE_DISC_IMPORT_TEMP)))
	{
		return 0;
	}
	io = SDL_IOFromFile(probe, "wb");
	if (io == NULL)
	{
		return 0;
	}
	SDL_CloseIO(io);
	SDL_RemovePath(probe);
	return 1;
}

// Pref-path fallback (used when the folder next to the executable is read-only).
internal char *NativeDiscImport_PrefBase(void)
{
	return SDL_GetPrefPath(NATIVE_DISC_IMPORT_PREF_ORG, NATIVE_DISC_IMPORT_PREF_APP);
}

// Imports one picked file into <base>/assets/ctr-u.bin. On failure writes a user message to err.
internal int NativeDiscImport_ImportFile(const char *picked, const char *base, char *err, size_t errSize)
{
	char assetsDir[NATIVE_ASSETS_PATH_MAX];
	char temp[NATIVE_ASSETS_PATH_MAX];
	char target[NATIVE_ASSETS_PATH_MAX];
	char source[NATIVE_ASSETS_PATH_MAX];
	char boot[32];
	const char *ext = NativeDiscImport_Extension(picked);
	enum NativeDiscCheck check;

	if (!NativeDiscImport_AssetsDirFor(base, assetsDir, sizeof(assetsDir)) ||
	    !NativePath_Join(temp, sizeof(temp), NativeStr8_FromCString(assetsDir), NATIVE_STR8_LIT(NATIVE_DISC_IMPORT_TEMP)) ||
	    !NativePath_Join(target, sizeof(target), NativeStr8_FromCString(assetsDir), NATIVE_STR8_LIT(NATIVE_DISC_IMPORT_TARGET)))
	{
		SDL_snprintf(err, errSize, "Could not create the folder %s.", assetsDir);
		return 0;
	}
	SDL_RemovePath(temp);

	if (SDL_strcasecmp(ext, "chd") == 0)
	{
		Platform_Log("[CTR Native] Converting %s\n", picked);
		if (!NativeDiscImport_ChdToBin(picked, temp, err, errSize))
		{
			SDL_RemovePath(temp);
			return 0;
		}
		check = NativeDiscImport_Check(temp, boot, sizeof(boot));
	}
	else
	{
		if (SDL_strcasecmp(ext, "cue") == 0)
		{
			if (!NativeDiscImport_CueDataTrack(picked, source, sizeof(source)))
			{
				SDL_snprintf(err, errSize, "The .cue file does not name a data track (FILE \"...\" BINARY).");
				return 0;
			}
		}
		else
		{
			SDL_strlcpy(source, picked, sizeof(source));
		}

		// Check before copying: no point copying 700 MB of the wrong file.
		check = NativeDiscImport_Check(source, boot, sizeof(boot));
		if ((check == NATIVE_DISC_UNREADABLE) && (SDL_strcasecmp(ext, "cue") == 0))
		{
			SDL_snprintf(err, errSize, "The track named by the .cue was not found next to it:\n%s", source);
			return 0;
		}
		if (check == NATIVE_DISC_OK)
		{
			Platform_Log("[CTR Native] Copying %s\n", source);
			if (!NativeDiscImport_CopyFile(source, temp))
			{
				SDL_RemovePath(temp);
				SDL_snprintf(err, errSize, "Could not copy the disc image to %s (disk full?).", assetsDir);
				return 0;
			}
			check = NativeDiscImport_Check(temp, boot, sizeof(boot));
		}
	}

	if (check != NATIVE_DISC_OK)
	{
		SDL_RemovePath(temp);
		NativeDiscImport_CheckMessage(check, boot, err, errSize);
		return 0;
	}

	SDL_RemovePath(target);
	if (!SDL_RenamePath(temp, target))
	{
		SDL_RemovePath(temp);
		SDL_snprintf(err, errSize, "Could not finish the import (%s).", SDL_GetError());
		return 0;
	}

	Platform_Log("[CTR Native] Disc image imported to %s\n", target);
	return 1;
}

internal void SDLCALL NativeDiscImport_DialogDone(void *userdata, const char *const *filelist, int filter)
{
	struct NativeDiscDialogState *state = (struct NativeDiscDialogState *)userdata;
	(void)filter;

	if (filelist == NULL)
	{
		state->failed = 1;
	}
	else if (filelist[0] != NULL)
	{
		SDL_strlcpy(state->path, filelist[0], sizeof(state->path));
	}
	SDL_SetAtomicInt(&state->done, 1);
}

// 1 = picked a file (path in state), 0 = cancelled, -1 = no dialog available.
internal int NativeDiscImport_Pick(struct NativeDiscDialogState *state)
{
	local_persist const SDL_DialogFileFilter filters[] = {
	    {"PlayStation disc image (.bin, .cue, .chd, .iso, .img)", "bin;cue;chd;iso;img"},
	    {"All files", "*"},
	};

	SDL_zerop(state);
	SDL_ShowOpenFileDialog(NativeDiscImport_DialogDone, state, NULL, filters, SDL_arraysize(filters), NULL, false);
	while (!SDL_GetAtomicInt(&state->done))
	{
		SDL_Event event;
		while (SDL_PollEvent(&event))
		{
		}
		SDL_Delay(15);
	}

	if (state->failed)
	{
		Platform_LogError("[CTR Native] File dialog unavailable: %s\n", SDL_GetError());
		return -1;
	}
	return state->path[0] != 0;
}

// 1 = ok ("Select disc image..."), 0 = quit.
internal int NativeDiscImport_Ask(const char *title, const char *text, int isError)
{
	local_persist const SDL_MessageBoxButtonData buttons[] = {
	    {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"},
	    {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Select disc image..."},
	};
	SDL_MessageBoxData data;
	int button = 0;

	SDL_zero(data);
	data.flags = isError ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_INFORMATION;
	data.title = title;
	data.message = text;
	data.numbuttons = SDL_arraysize(buttons);
	data.buttons = buttons;
	if (!SDL_ShowMessageBox(&data, &button))
	{
		// No message box support: go straight to the file dialog.
		Platform_Log("[CTR Native] %s\n", text);
		return 1;
	}
	return button == 1;
}

internal int NativeDiscImport_HasGameData(void)
{
	char path[NATIVE_ASSETS_PATH_MAX];

	return s_nativeDiscImageAvailable || NativeAssets_ResolvePath(NATIVE_ASSETS_BIGFILE_PATH, path, sizeof(path));
}

// Runs the first-run import when no usable game data was found. Returns 1 when game data is
// available afterwards (already present or imported), 0 when the player quit or it failed.
int NativeDiscImport_EnsureDisc(void)
{
	struct NativeDiscDialogState state;
	char base[NATIVE_ASSETS_PATH_MAX];
	char assetsDir[NATIVE_ASSETS_PATH_MAX];
	char message[1024];
	char err[512];
	int isError = 0;

	if (NativeDiscImport_HasGameData())
	{
		return 1;
	}

	if (!SDL_Init(SDL_INIT_VIDEO))
	{
		Platform_LogError("[CTR Native] No display for the disc picker: %s\n", SDL_GetError());
		return 0;
	}

	// Prefer the folder next to the executable; fall back to the per-user data folder.
	SDL_strlcpy(base, NativeAssets_GetBaseDir(), sizeof(base));
	if (!NativeDiscImport_AssetsDirFor(base, assetsDir, sizeof(assetsDir)) || !NativeDiscImport_ProbeWritable(assetsDir))
	{
		char *pref = NativeDiscImport_PrefBase();
		if (pref == NULL)
		{
			Platform_LogError("[CTR Native] No writable folder for the disc image: %s\n", SDL_GetError());
			return 0;
		}
		SDL_strlcpy(base, pref, sizeof(base));
		SDL_free(pref);
		if (!NativeDiscImport_AssetsDirFor(base, assetsDir, sizeof(assetsDir)))
		{
			Platform_LogError("[CTR Native] Could not create %s\n", assetsDir);
			return 0;
		}
	}

	SDL_snprintf(message, sizeof(message),
	             "Crash Team Racing needs your own disc image (NTSC-U, SCUS-94426). No game data is included.\n\n"
	             "Select a .bin (raw MODE2/2352), .cue + .bin, .chd or raw .iso/.img. It is checked and copied to:\n"
	             "%s/" NATIVE_DISC_IMPORT_TARGET,
	             assetsDir);

	for (;;)
	{
		int picked;

		if (!NativeDiscImport_Ask("CTR Native - disc image", message, isError))
		{
			return 0;
		}

		picked = NativeDiscImport_Pick(&state);
		if (picked < 0)
		{
			SDL_snprintf(err, sizeof(err),
			             "No file dialog is available on this system (install xdg-desktop-portal or zenity).\n"
			             "Put your raw BIN dump at %s/" NATIVE_DISC_IMPORT_TARGET " and start the game again.",
			             assetsDir);
			SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "CTR Native - disc image", err, NULL);
			Platform_LogError("[CTR Native] %s\n", err);
			return 0;
		}
		if (picked == 0)
		{
			return 0;
		}

		if (NativeDiscImport_ImportFile(state.path, base, err, sizeof(err)))
		{
			return NativeAssets_SetBaseDir(NativeStr8_FromCString(base)) && NativeDiscImport_HasGameData();
		}

		Platform_LogError("[CTR Native] %s: %s\n", state.path, err);
		SDL_snprintf(message, sizeof(message), "%s\n\nSelect another disc image?", err);
		isError = 1;
	}
}

#endif
