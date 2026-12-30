// Headless stand-in for SDL3 + OpenGL ES, for tests/ptr32/run.py. Time only advances when the game
// waits, there is no window, sound only goes to the log, and every upload to the "GPU" goes into a log, so two
// builds of the game can be compared line by line.
//
//   harness DATA_DIR OUT_DIR FRAMES DUMP_EVERY [FIRST-LAST:KEY ...]     SDL scancode held on those frames
#include <SDL3/SDL.h>
#include <SDL3/SDL_system.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ucontext.h>
#include <unistd.h>

#include <platform/native_lowmem.h>

extern int SDL_main(int argc, char *argv[]);
extern int Harness_Dump(const char *path);
extern int Harness_LoadingStage(void);
extern int Harness_Player(int out[5]);
extern void Harness_SetLevel(int level, unsigned mode);

static const char *s_dataDir;
static const char *s_outDir;
static FILE *s_log;
static int s_frames;
static int s_dumpEvery;
static int s_frame;
static uint64_t s_nowNs = 1000000000ull;
static int s_keyArgc;
static char **s_keyArgv;
static bool s_keys[SDL_SCANCODE_COUNT];

static uint32_t Hash(const void *data, size_t size)
{
	const uint8_t *p = (const uint8_t *)data;
	uint32_t h = 2166136261u;
	while (size-- != 0) h = (h ^ *p++) * 16777619u;
	return h;
}

// --- OpenGL ES ---------------------------------------------------------------------------------

typedef unsigned int GLu;
static GLu s_nextName = 1;
static long GlNothing(void) { return 0; }
static void GlGen(int n, GLu *out) { while (n-- > 0) *out++ = s_nextName++; }
static GLu GlCreate(void) { return s_nextName++; }
static const char *GlGetString(GLu name)
{
	return (name == 0x1F02) ? "OpenGL ES 3.0 harness" : (name == 0x1F03) ? "" : "harness";
}
static const char *GlGetStringi(GLu name, GLu i) { (void)name; (void)i; return ""; }
static void GlGetIv(GLu object, GLu name, int *out) { (void)object; *out = (name == 0x8B84) ? 0 : 1; } // no info log
static void GlGetIntegerv(GLu name, int *out) { *out = (name == 0x821D) ? 1 : (name == 0x0BA2 || name == 0x0C10) ? (memset(out, 0, 16), 0) : 0; }
static void GlGetFloatv(GLu name, float *out) { (void)name; memset(out, 0, 16); }
static GLu GlFramebufferStatus(GLu target) { (void)target; return 0x8CD5; }
static void GlBufferSubData(GLu target, intptr_t offset, intptr_t size, const void *data)
{
	(void)target;
	fprintf(s_log, "  vertices %ld+%ld %08x\n", (long)offset, (long)size, Hash(data, (size_t)size));
}
static void GlTexSubImage2D(GLu target, int level, int x, int y, int w, int h, GLu format, GLu type, const void *data)
{
	(void)target; (void)level;
	fprintf(s_log, "  texture %d,%d %dx%d %x/%x %d\n", x, y, w, h, format, type, data != NULL);
}
static void GlDrawArrays(GLu mode, int first, int count) { fprintf(s_log, "  draw %u %d+%d\n", mode, first, count); }
static void GlReadPixels(int x, int y, int w, int h, GLu format, GLu type, void *data)
{
	(void)x; (void)y; (void)format; (void)type;
	memset(data, 0, (size_t)w * (size_t)h * 4u);
}

SDL_FunctionPointer SDL_GL_GetProcAddress(const char *name)
{
	static const struct { const char *name; void *fn; } table[] = {
	    {"glGetString", (void *)GlGetString},       {"glGetStringi", (void *)GlGetStringi},
	    {"glGetShaderiv", (void *)GlGetIv},         {"glGetProgramiv", (void *)GlGetIv},
	    {"glGetQueryObjectuiv", (void *)GlGetIv},   {"glGetIntegerv", (void *)GlGetIntegerv},
	    {"glGetFloatv", (void *)GlGetFloatv},       {"glCheckFramebufferStatus", (void *)GlFramebufferStatus},
	    {"glCreateProgram", (void *)GlCreate},      {"glCreateShader", (void *)GlCreate},
	    {"glBufferSubData", (void *)GlBufferSubData}, {"glTexSubImage2D", (void *)GlTexSubImage2D},
	    {"glDrawArrays", (void *)GlDrawArrays},     {"glReadPixels", (void *)GlReadPixels},
	};
	for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); i++)
	{
		if (strcmp(name, table[i].name) == 0) return (SDL_FunctionPointer)table[i].fn;
	}
	if (strncmp(name, "glGen", 5) == 0 && strcmp(name, "glGenerateMipmap") != 0) return (SDL_FunctionPointer)GlGen;
	return (SDL_FunctionPointer)GlNothing;
}

// SDL calls the game's audio callback on a thread of its own, with the stack wherever the system puts
// it (above 4 GiB on 64 bits). Same here, but one frame of samples at a time and always at the same point.
static SDL_AudioStreamCallback s_audioCallback;
static void *s_audioUser;
static unsigned s_audioHash = 2166136261u;

static void *AudioThread(void *arg)
{
	(void)arg;
	s_audioCallback(s_audioUser, (SDL_AudioStream *)&s_frame, 44100 / 30 * 4, 44100 / 30 * 4);
	return NULL;
}

bool SDL_GL_SwapWindow(SDL_Window *window)
{
	char path[1024];
	int player[5];
	(void)window;

	s_frame++;
	if (getenv("HARNESS_LEVEL") != NULL)
	{
		int level = 0;
		unsigned mode = 0;

		sscanf(getenv("HARNESS_LEVEL"), "%d,%x", &level, &mode);
		Harness_SetLevel(level, mode);
	}
	if (getenv("HARNESS_WHERE") != NULL && s_frame == atoi(getenv("HARNESS_WHERE")))
	{
		__builtin_trap(); // to see where the game is at that frame
	}
	if (s_audioCallback != NULL)
	{
		pthread_t thread;

		if (pthread_create(&thread, NULL, AudioThread, NULL) != 0)
		{
			abort();
		}
		pthread_join(thread, NULL);
	}
	fprintf(s_log, "frame %d time %llu stage %d audio %08x\n", s_frame, (unsigned long long)(s_nowNs / 1000), Harness_LoadingStage(), s_audioHash);
	if (Harness_Player(player))
	{
		fprintf(s_log, "  player %d %d %d speed %d item %d\n", player[0], player[1], player[2], player[3], player[4]);
	}
	if (s_frame % s_dumpEvery == 0)
	{
		snprintf(path, sizeof(path), "%s/%05d.dump", s_outDir, s_frame);
		Harness_Dump(path);
	}
	if (s_frame >= s_frames)
	{
		fprintf(s_log, "end\n");
		fclose(s_log);
		printf("harness: %d frames\n", s_frame);
		fflush(stdout);
		_exit(0);
	}
	memset(s_keys, 0, sizeof(s_keys));
	for (int i = 0; i < s_keyArgc; i++)
	{
		int first, last, key;
		if (sscanf(s_keyArgv[i], "%d-%d:%d", &first, &last, &key) == 3 && s_frame >= first && s_frame <= last) s_keys[key] = true;
	}
	return true;
}

SDL_GLContext SDL_GL_CreateContext(SDL_Window *w) { (void)w; return (SDL_GLContext)&s_frame; }
bool SDL_GL_SetAttribute(SDL_GLAttr a, int v) { (void)a; (void)v; return true; }
bool SDL_GL_SetSwapInterval(int i) { (void)i; return true; }
bool SDL_GL_ExtensionSupported(const char *e) { (void)e; return false; }

// --- Window, events, input ---------------------------------------------------------------------

SDL_Window *SDL_CreateWindow(const char *t, int w, int h, SDL_WindowFlags f) { (void)t; (void)w; (void)h; (void)f; return (SDL_Window *)&s_frame; }
void SDL_DestroyWindow(SDL_Window *w) { (void)w; }
bool SDL_GetWindowSize(SDL_Window *win, int *w, int *h) { (void)win; *w = 800; *h = 600; return true; }
bool SDL_GetWindowSizeInPixels(SDL_Window *win, int *w, int *h) { return SDL_GetWindowSize(win, w, h); }
SDL_WindowFlags SDL_GetWindowFlags(SDL_Window *w) { (void)w; return 0; }
bool SDL_SetWindowFullscreen(SDL_Window *w, bool f) { (void)w; (void)f; return true; }
bool SDL_HideCursor(void) { return true; }
bool SDL_ShowCursor(void) { return true; }
bool SDL_PollEvent(SDL_Event *e) { (void)e; return false; }
void SDL_PumpEvents(void) {}
const bool *SDL_GetKeyboardState(int *n) { if (n) *n = SDL_SCANCODE_COUNT; return s_keys; }
int SDL_AddGamepadMappingsFromFile(const char *f) { (void)f; return 0; }
SDL_JoystickID *SDL_GetGamepads(int *n) { if (n) *n = 0; return (SDL_JoystickID *)calloc(1, sizeof(SDL_JoystickID)); }
bool SDL_IsGamepad(SDL_JoystickID id) { (void)id; return false; }
SDL_Gamepad *SDL_OpenGamepad(SDL_JoystickID id) { (void)id; return NULL; }
void SDL_CloseGamepad(SDL_Gamepad *g) { (void)g; }
bool SDL_GamepadConnected(SDL_Gamepad *g) { (void)g; return false; }
Sint16 SDL_GetGamepadAxis(SDL_Gamepad *g, SDL_GamepadAxis a) { (void)g; (void)a; return 0; }
bool SDL_GetGamepadButton(SDL_Gamepad *g, SDL_GamepadButton b) { (void)g; (void)b; return false; }
SDL_Joystick *SDL_GetGamepadJoystick(SDL_Gamepad *g) { (void)g; return NULL; }
SDL_PropertiesID SDL_GetGamepadProperties(SDL_Gamepad *g) { (void)g; return 0; }
SDL_JoystickID SDL_GetJoystickID(SDL_Joystick *j) { (void)j; return 0; }
bool SDL_RumbleGamepad(SDL_Gamepad *g, Uint16 a, Uint16 b, Uint32 c) { (void)g; (void)a; (void)b; (void)c; return true; }
bool SDL_GetBooleanProperty(SDL_PropertiesID p, const char *n, bool d) { (void)p; (void)n; return d; }

// --- Time --------------------------------------------------------------------------------------

Uint64 SDL_GetPerformanceFrequency(void) { return 1000000000ull; }
Uint64 SDL_GetPerformanceCounter(void) { return s_nowNs += 1000; }
void SDL_DelayPrecise(Uint64 ns) { s_nowNs += ns; }
void SDL_Delay(Uint32 ms) { s_nowNs += ms * 1000000ull; }

// --- Audio: the samples only go to the log -------------------------------------------------------

SDL_AudioStream *SDL_OpenAudioDeviceStream(SDL_AudioDeviceID id, const SDL_AudioSpec *spec, SDL_AudioStreamCallback cb, void *u)
{
	(void)id; (void)spec;
	s_audioCallback = cb;
	s_audioUser = u;
	return (SDL_AudioStream *)&s_frame;
}
bool SDL_ResumeAudioStreamDevice(SDL_AudioStream *s) { (void)s; return true; }
bool SDL_ClearAudioStream(SDL_AudioStream *s) { (void)s; return true; }
void SDL_DestroyAudioStream(SDL_AudioStream *s) { (void)s; }
bool SDL_LockAudioStream(SDL_AudioStream *s) { (void)s; return true; }
bool SDL_UnlockAudioStream(SDL_AudioStream *s) { (void)s; return true; }
bool SDL_PutAudioStreamData(SDL_AudioStream *s, const void *b, int n)
{
	(void)s;
	s_audioHash = (s_audioHash ^ Hash(b, (size_t)n)) * 16777619u;
	return true;
}
int SDL_GetAudioStreamQueued(SDL_AudioStream *s) { (void)s; return 0; }
SDL_AudioDeviceID SDL_GetAudioStreamDevice(SDL_AudioStream *s) { (void)s; return 1; }
bool SDL_GetAudioDeviceFormat(SDL_AudioDeviceID d, SDL_AudioSpec *s, int *n) { (void)d; s->format = SDL_AUDIO_S16; s->channels = 2; s->freq = 44100; if (n) *n = 512; return true; }
bool SDL_GetAudioStreamFormat(SDL_AudioStream *st, SDL_AudioSpec *a, SDL_AudioSpec *b)
{
	(void)st;
	if (a) SDL_GetAudioDeviceFormat(1, a, NULL);
	if (b) SDL_GetAudioDeviceFormat(1, b, NULL);
	return true;
}
const char *SDL_GetCurrentAudioDriver(void) { return "harness"; }

// --- The rest ------------------------------------------------------------------------------------

bool SDL_Init(SDL_InitFlags f) { (void)f; return true; }
bool SDL_InitSubSystem(SDL_InitFlags f) { (void)f; return true; }
void SDL_QuitSubSystem(SDL_InitFlags f) { (void)f; }
void SDL_Quit(void) {}
const char *SDL_GetError(void) { return "harness"; }
bool SDL_SetHint(const char *n, const char *v) { (void)n; (void)v; return true; }
const char *SDL_GetHint(const char *n) { (void)n; return NULL; }
const char *SDL_GetAndroidExternalStoragePath(void) { return s_dataDir; }
const char *SDL_GetAndroidInternalStoragePath(void) { return s_dataDir; }
const char *SDL_GetBasePath(void) { return s_dataDir; }
void *SDL_GetAndroidJNIEnv(void) { return NULL; }
void *SDL_GetAndroidActivity(void) { return NULL; }
char *Platform_Android_GetStoredPath(void) { return NULL; }
SDL_Surface *SDL_CreateSurfaceFrom(int w, int h, SDL_PixelFormat f, void *p, int pitch) { (void)w; (void)h; (void)f; (void)p; (void)pitch; return NULL; }
void SDL_DestroySurface(SDL_Surface *s) { (void)s; }
bool SDL_SaveBMP(SDL_Surface *s, const char *f) { (void)s; (void)f; return false; }
void SDL_free(void *p) { free(p); }
void *SDL_malloc(size_t n) { return malloc(n); }
char *SDL_strdup(const char *s) { return strdup(s); }
int SDL_strcmp(const char *a, const char *b) { return strcmp(a, b); }
int SDL_strcasecmp(const char *a, const char *b) { return strcasecmp(a, b); }
int SDL_snprintf(char *d, size_t n, const char *f, ...)
{
	va_list ap;
	int r;
	va_start(ap, f);
	r = vsnprintf(d, n, f, ap);
	va_end(ap);
	return r;
}
int __android_log_print(int prio, const char *tag, const char *fmt, ...)
{
	va_list ap;
	(void)prio;
	printf("%s: ", tag);
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	return printf("\n");
}
int __android_log_write(int prio, const char *tag, const char *text) { return __android_log_print(prio, tag, "%s", text); }

// Where it crashed, for llvm-symbolizer.
static void OnCrash(int sig, siginfo_t *info, void *context)
{
	const ucontext_t *uc = (const ucontext_t *)context;
	unsigned long pc;
	unsigned long caller = 0;
#if defined(__x86_64__)
	pc = (unsigned long)uc->uc_mcontext.gregs[REG_RIP];
	caller = *(unsigned long *)uc->uc_mcontext.gregs[REG_RSP];
#elif defined(__i386__)
	pc = (unsigned long)uc->uc_mcontext.gregs[REG_EIP];
	caller = *(unsigned long *)uc->uc_mcontext.gregs[REG_ESP];
#else
	pc = (unsigned long)uc->uc_mcontext.pc;
	caller = (unsigned long)uc->uc_mcontext.regs[30];
#endif
	fprintf(stderr, "harness: signal %d at pc 0x%lx (top of stack or lr 0x%lx), address %p, frame %d\n", sig, pc, caller, info->si_addr, s_frame);
#if defined(__x86_64__)
	// The game keeps frame pointers there: the callers, while they look like a stack.
	for (unsigned long *frame = (unsigned long *)uc->uc_mcontext.gregs[REG_RBP]; frame != NULL && ((unsigned long)frame & 7) == 0;)
	{
		unsigned long *next = (unsigned long *)frame[0];

		fprintf(stderr, "harness: caller 0x%lx\n", frame[1]);
		if (next <= frame || next - frame > 0x20000)
		{
			break;
		}
		frame = next;
	}
#endif
	fflush(NULL);
	_exit(100 + sig);
}

int main(int argc, char **argv)
{
	static char altStack[65536];
	stack_t ss = {.ss_sp = altStack, .ss_size = sizeof(altStack)};
	struct sigaction sa = {.sa_sigaction = OnCrash, .sa_flags = SA_SIGINFO | SA_ONSTACK};
	char path[1024];
	char *gameArgv[] = {(char *)"harness", NULL};
	int result = 1;

	if (argc < 5)
	{
		fprintf(stderr, "usage: %s DATA_DIR OUT_DIR FRAMES DUMP_EVERY [FIRST-LAST:SCANCODE ...]\n", argv[0]);
		return 2;
	}
	sigaltstack(&ss, NULL);
	sigaction(SIGSEGV, &sa, NULL);
	sigaction(SIGBUS, &sa, NULL);
	sigaction(SIGFPE, &sa, NULL);
	sigaction(SIGILL, &sa, NULL);
	s_dataDir = argv[1];
	s_outDir = argv[2];
	s_frames = atoi(argv[3]);
	s_dumpEvery = atoi(argv[4]);
	s_keyArgc = argc - 5;
	s_keyArgv = argv + 5;
	snprintf(path, sizeof(path), "%s/gpu.log", s_outDir);
	s_log = fopen(path, "w");
	if (s_log == NULL) return 2;

#if defined(__LP64__)
	if (!NativeLowmem_Run(SDL_main, 1, gameArgv, 8u << 20, &result))
	{
		fprintf(stderr, "no low stack\n");
		return 3;
	}
#else
	result = SDL_main(1, gameArgv);
#endif
	fclose(s_log);
	printf("harness: the game returned %d after %d frames\n", result, s_frame);
	return 0;
}

// A static program has no dynamic loader; only the desktop GL loader, unused here, asks for it.
void *dlopen(const char *f, int m) { (void)f; (void)m; return NULL; }
void *dlsym(void *h, const char *n) { (void)h; (void)n; return NULL; }
int dlclose(void *h) { (void)h; return 0; }
