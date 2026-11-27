package com.ctrnative;

import java.io.File;
import java.util.List;
import java.util.Locale;

/**
 * Game specific rules for the ROM transfer: the player's own Crash Team Racing (USA) disc as a
 * raw 2352-byte image, saved as ctr-u.bin. Accepted as .bin (+ .cue), .chd (converted on the
 * watch) or a raw-sector .iso/.img. The game streams from it while it runs, so it stays on the
 * watch. BIGFILE.BIG alone is not accepted: without the rest of the disc the game cannot start.
 */
final class RomInboxConfig {
    private RomInboxConfig() {}

    static final String GAME = "Crash Team Racing";
    static final int ACCENT = 0xFFFF8A1F;
    static final String ACCEPT = ".bin,.cue,.chd,.iso,.img,application/octet-stream";
    /** A full CD image is at most ~800 MB. */
    static final long MAX_UPLOAD = 900L << 20;
    static final boolean MULTI = true;
    /** Boot executable of Crash Team Racing (USA), SCUS-94426. */
    private static final String BOOT_USA = "SCUS_944.26";

    static String hint(String lang) {
        return "pt".equals(lang)
                ? "Envie a imagem do seu disco de Crash Team Racing (USA): o .bin junto com o .cue, ou um .chd. Uma imagem inteira leva alguns minutos."
                : "Send your Crash Team Racing (USA) disc image: the .bin together with the .cue, or a .chd. A full image takes a few minutes.";
    }

    static boolean wants(String name, long size) {
        return Ps1Disc.isDiscFile(name) && size > 0 && size <= MAX_UPLOAD;
    }

    static String refuseKey(String name, long size) { return Ps1Disc.refuseKey(name); }

    /** A .chd is converted next to itself: the raw image is up to ~2.5x bigger. */
    static long extraSpace(String name, long size) {
        return name != null && name.toLowerCase(Locale.ROOT).endsWith(".chd") ? size * 5 / 2 : 0;
    }

    static File install(List<File> staged, File targetDir, RomInbox.Progress p) throws RomInbox.Refused {
        List<File> images = Ps1Disc.rawImages(staged, p);
        File raw = images.get(0);
        String boot = Ps1Disc.bootExe(raw);
        if (boot != null && !BOOT_USA.equals(boot)) throw new RomInbox.Refused("wrongGame");
        File dest = new File(targetDir, "ctr-u.bin");
        if (!Ps1Disc.move(raw, dest)) throw new RomInbox.Refused("cut");
        return dest;
    }
}
