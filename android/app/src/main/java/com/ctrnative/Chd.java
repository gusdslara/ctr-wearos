package com.ctrnative;

import java.io.File;

/**
 * .chd -> raw .bin through libchdr (native library "chdconv", built from
 * android/wear/src/main/cpp/chd_jni.c for both apps). Phone-app variant of the watch's
 * Chd class: same JNI contract, but without the watch's RomInbox types.
 */
final class Chd {

    private Chd() {}

    /** Called by the native side with 0..100. */
    interface Progress { void update(int percent); }

    private static final boolean LOADED;
    static {
        boolean ok;
        try {
            System.loadLibrary("chdconv");
            ok = true;
        } catch (Throwable t) {
            ok = false;
        }
        LOADED = ok;
    }

    static boolean available() { return LOADED; }

    private static native int convert(String chd, String bin, Object progress);

    /** 0 on success; -3 means the CHD has no raw sectors (made from a 2048-byte ISO). */
    static int toBin(File chd, File bin, Progress progress) {
        if (!LOADED) return -100;
        int rc = convert(chd.getAbsolutePath(), bin.getAbsolutePath(), progress);
        if (rc != 0) bin.delete();
        return rc;
    }
}
