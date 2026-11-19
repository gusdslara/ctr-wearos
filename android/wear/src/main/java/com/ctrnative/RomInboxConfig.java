package com.ctrnative;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.util.Locale;

/**
 * Game specific rules for the Wi-Fi transfer: the raw PS1 disc image, saved as ctr-u.bin.
 * The game streams from it while it runs, so it stays on the watch. BIGFILE.BIG alone is not
 * accepted: without the rest of the extracted disc (SOUNDS/, XA/, ...) the game cannot start.
 */
final class RomInboxConfig {
    private RomInboxConfig() {}

    static final String GAME = "Crash Team Racing";
    static final int ACCENT = 0xFFFF8A1F;
    static final String ACCEPT = ".bin,application/octet-stream";
    /** A full CD image is at most ~800 MB. */
    static final long MAX_UPLOAD = 900L << 20;
    private static final int SECTOR = 2352;

    static String hint(String lang) {
        return "pt".equals(lang)
                ? "Envie a imagem do disco de Crash Team Racing (USA) em .bin (o arquivo grande, não o .cue). Uma imagem inteira leva alguns minutos."
                : "Send the Crash Team Racing (USA) disc image as .bin (the big file, not the .cue). A full image takes a few minutes.";
    }

    static String destName(String uploadName, long size) {
        if (size < (1L << 20) || size > MAX_UPLOAD) return null;
        String n = uploadName == null ? "" : uploadName.toLowerCase(Locale.ROOT);
        if (n.endsWith(".cue") || n.endsWith(".zip") || n.endsWith(".7z") || n.endsWith(".rar")) return null;
        return "ctr-u.bin";
    }

    /** null if acceptable, otherwise a Page text key. */
    static String validate(File f, String uploadName) {
        String n = uploadName == null ? "" : uploadName.toLowerCase(Locale.ROOT);
        if (f.length() % SECTOR != 0) return "notRom";
        try (RandomAccessFile raf = new RandomAccessFile(f, "r")) {
            byte[] sync = new byte[12];
            raf.readFully(sync);
            if (sync[0] != 0 || sync[11] != 0) return "notRom";
            for (int i = 1; i <= 10; i++) if ((sync[i] & 0xFF) != 0xFF) return "notRom";
            // ISO 9660 primary volume descriptor in sector 16 (Mode 2 Form 1: data at +24).
            byte[] pvd = new byte[6];
            raf.seek(16L * SECTOR + 24);
            raf.readFully(pvd);
            if (pvd[0] != 1 || !new String(pvd, 1, 5, "US-ASCII").equals("CD001")) return "notRom";
            return null;
        } catch (IOException e) {
            return "notRom";
        }
    }
}
