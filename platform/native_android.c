#ifdef __ANDROID__
#include <SDL3/SDL.h>
#include <SDL3/SDL_system.h>
#include <jni.h>
#include "platform/native_log.h"

/* Optional asset folder override from the activity's static getStoredAssetPath(): the Wear OS app
 * returns its app-private assets folder; the phone app has no such method (NULL here), so the
 * game uses SDL's external storage path, where the launcher imports ctr-u.bin. */
char* Platform_Android_GetStoredPath(void) {
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    if (!env) return NULL;
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (!activity) return NULL;
    jclass clazz = (*env)->GetObjectClass(env, activity);
    if (!clazz) return NULL;
    jmethodID methodId = (*env)->GetStaticMethodID(env, clazz, "getStoredAssetPath", "()Ljava/lang/String;");
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        methodId = NULL;
    }

    char* result = NULL;
    if (methodId) {
        jstring jPath = (jstring)(*env)->CallStaticObjectMethod(env, clazz, methodId);
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
            jPath = NULL;
        }
        if (jPath) {
            const char* pathChars = (*env)->GetStringUTFChars(env, jPath, NULL);
            if (pathChars) {
                result = SDL_strdup(pathChars);
                (*env)->ReleaseStringUTFChars(env, jPath, pathChars);
            }
            (*env)->DeleteLocalRef(env, jPath);
        }
    }

    (*env)->DeleteLocalRef(env, activity);
    (*env)->DeleteLocalRef(env, clazz);
    return result;
}


#endif
