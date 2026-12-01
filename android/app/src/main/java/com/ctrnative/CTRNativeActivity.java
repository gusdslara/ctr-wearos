package com.ctrnative;

import org.libsdl.app.SDLActivity;

/**
 * Game activity (SDL). Not exported: it is only started by {@link CTRNativeLauncherActivity}
 * once the player's own disc is in app storage as {@code <external files>/assets/ctr-u.bin}.
 * The native side finds it through SDL's external storage path; no user folder or
 * storage permission is involved.
 */
public class CTRNativeActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] {
            "SDL3",
            "ctr_native"
        };
    }
}
