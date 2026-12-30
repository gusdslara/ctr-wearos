// arm64-v8a entry point (libctr_native.so). The game itself is libctr_game.so: here it is loaded below
// 2 GiB and run on a thread whose stack is there too, because its pointers have 32 bits
// (docs/MEMORY_MODEL.md, "64-bit builds"). SDLActivity finds SDL_main here as in the 32-bit builds.

#include <platform/native_lowmem.h>

#include <android/dlext.h>
#include <android/log.h>
#include <dlfcn.h>
#include <jni.h>
#include <stdatomic.h>
#include <sys/mman.h>

#define CTR_GAME_LIBRARY   "libctr_game.so"
#define CTR_GAME_RESERVED  (96u * 1024u * 1024u)
#define CTR_GAME_STACK     (8u * 1024u * 1024u)
#define CTR_LOG(...)       __android_log_print(ANDROID_LOG_INFO, "CTR-Native", __VA_ARGS__)
#define CTR_LOG_ERROR(...) __android_log_print(ANDROID_LOG_ERROR, "CTR-Native", __VA_ARGS__)

// The Java side only knows this library (System.loadLibrary), so the overlay's native methods come
// here and go on to the ones of the same name in the game. Values set before the game is loaded are
// kept and handed over then, as the overlay starts first.
#define OVERLAY(name) Java_com_ctrnative_WearTouchOverlay_##name

static _Atomic(void (*)(JNIEnv *, jclass, jint)) s_setTouchButtons;
static _Atomic(void (*)(JNIEnv *, jclass, jint)) s_setZoomMode;
static _Atomic(void (*)(JNIEnv *, jclass, jboolean, jint, jint)) s_setAnalog;
static _Atomic(jboolean (*)(JNIEnv *, jclass)) s_isInMenu;
static atomic_int s_zoomMode = -1; // -1: never set

JNIEXPORT void JNICALL OVERLAY(nativeSetTouchButtons)(JNIEnv *env, jclass clazz, jint buttons)
{
	void (*game)(JNIEnv *, jclass, jint) = atomic_load(&s_setTouchButtons);
	if (game != NULL)
	{
		game(env, clazz, buttons);
	}
}

JNIEXPORT void JNICALL OVERLAY(nativeSetWearAnalog)(JNIEnv *env, jclass clazz, jboolean active, jint lx, jint ly)
{
	void (*game)(JNIEnv *, jclass, jboolean, jint, jint) = atomic_load(&s_setAnalog);
	if (game != NULL)
	{
		game(env, clazz, active, lx, ly);
	}
}

JNIEXPORT void JNICALL OVERLAY(nativeSetWearZoomMode)(JNIEnv *env, jclass clazz, jint mode)
{
	void (*game)(JNIEnv *, jclass, jint);

	atomic_store(&s_zoomMode, mode);
	game = atomic_load(&s_setZoomMode);
	if (game != NULL)
	{
		game(env, clazz, mode);
	}
}

JNIEXPORT jboolean JNICALL OVERLAY(nativeIsInMenu)(JNIEnv *env, jclass clazz)
{
	jboolean (*game)(JNIEnv *, jclass) = atomic_load(&s_isInMenu);
	return (game != NULL) ? game(env, clazz) : JNI_FALSE;
}

static int ConnectOverlay(void *library)
{
#define OVERLAY_SYMBOL(name) dlsym(library, "Java_com_ctrnative_WearTouchOverlay_" name)
	void *touch = OVERLAY_SYMBOL("nativeSetTouchButtons");
	void *analog = OVERLAY_SYMBOL("nativeSetWearAnalog");
	void *zoom = OVERLAY_SYMBOL("nativeSetWearZoomMode");
	void *menu = OVERLAY_SYMBOL("nativeIsInMenu");

	if ((touch == NULL) || (analog == NULL) || (zoom == NULL) || (menu == NULL))
	{
		return 0;
	}
	atomic_store(&s_setTouchButtons, (void (*)(JNIEnv *, jclass, jint))touch);
	atomic_store(&s_setAnalog, (void (*)(JNIEnv *, jclass, jboolean, jint, jint))analog);
	atomic_store(&s_setZoomMode, (void (*)(JNIEnv *, jclass, jint))zoom);
	atomic_store(&s_isInMenu, (jboolean (*)(JNIEnv *, jclass))menu);
	if (atomic_load(&s_zoomMode) >= 0)
	{
		((void (*)(JNIEnv *, jclass, jint))zoom)(NULL, NULL, atomic_load(&s_zoomMode));
	}
	return 1;
}

static NativeLowmemMain LoadGame(void)
{
	static NativeLowmemMain s_main; // the library stays loaded for the life of the process
	android_dlextinfo info = {0};
	void *reserved;
	void *library;
	void *entry;

	if (s_main != NULL)
	{
		return s_main;
	}

	reserved = NativeLowmem_Reserve(CTR_GAME_RESERVED);
	if (reserved == NULL)
	{
		CTR_LOG_ERROR("No free memory below 2 GiB for the game");
		return NULL;
	}
	info.flags = ANDROID_DLEXT_RESERVED_ADDRESS;
	info.reserved_addr = reserved;
	info.reserved_size = CTR_GAME_RESERVED;
	library = android_dlopen_ext(CTR_GAME_LIBRARY, RTLD_NOW | RTLD_LOCAL, &info);
	if (library == NULL)
	{
		CTR_LOG_ERROR("Could not load " CTR_GAME_LIBRARY ": %s", dlerror());
		munmap(reserved, CTR_GAME_RESERVED);
		return NULL;
	}
	entry = dlsym(library, "SDL_main");
	if ((entry == NULL) || !NativeLowmem_Contains(entry, 0))
	{
		CTR_LOG_ERROR(CTR_GAME_LIBRARY " was loaded at %p, outside the reserved memory", entry);
		return NULL;
	}
	if (!ConnectOverlay(library))
	{
		CTR_LOG_ERROR(CTR_GAME_LIBRARY " does not export the overlay's functions");
		return NULL;
	}
	CTR_LOG("64-bit build: game loaded at %p", reserved);
	s_main = (NativeLowmemMain)entry;
	return s_main;
}

__attribute__((visibility("default"))) int SDL_main(int argc, char *argv[])
{
	NativeLowmemMain entry = LoadGame();
	int result = 1;

	if ((entry != NULL) && !NativeLowmem_Run(entry, argc, argv, CTR_GAME_STACK, &result))
	{
		CTR_LOG_ERROR("No stack below 2 GiB for the game");
	}
	return result;
}
