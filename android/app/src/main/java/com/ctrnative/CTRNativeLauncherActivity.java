package com.ctrnative;

import android.app.Activity;
import android.content.ClipData;
import android.content.ContentResolver;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.UriPermission;
import android.database.Cursor;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Entry point of the phone app ("bring your own ROM"). The player picks their own disc image with
 * the system file picker: a raw .bin/.img/.iso, a .chd (converted on the phone), or a .cue together
 * with its .bin. It is checked (raw MODE2/2352, ISO9660 PVD, boot file SCUS_944.26) and kept only
 * as {@code <external files>/assets/ctr-u.bin}, which the game streams from. Temporary copies are
 * deleted on success and on failure, and copies left by older versions are removed once.
 */
public final class CTRNativeLauncherActivity extends Activity {
    private static final String TAG = "CTRNativeLauncher";
    private static final int REQUEST_DISC_IMAGE = 1001;
    private static final int COPY_BUFFER_SIZE = 1024 * 1024;
    private static final int RAW_SECTOR_SIZE = 2352;
    private static final int PVD_LBA = 16;
    private static final int FORM1_DATA_OFFSET = 24;
    private static final String BOOT_EXE = "SCUS_944.26";
    private static final String TARGET_NAME = "ctr-u.bin";
    private static final String TEMP_BIN = "ctr-u.bin.importing";
    private static final String TEMP_CHD = "ctr-u.chd.importing";

    /** Bump when a new version needs to clean up what older versions left behind. */
    private static final int STORAGE_LAYOUT = 2;
    private static final String PREFS = "CTRNativeLauncher";
    private static final String KEY_LAYOUT = "storageLayout";
    /** Preferences of the old in-game picker (CTRNativeActivity up to 0.1.0-beta.7.3). */
    private static final String LEGACY_PREFS = "CTRNativePrefs";

    private Button importButton;
    private ProgressBar importProgress;
    private TextView statusText;
    private boolean importInProgress;

    /** A refused import, with a message for the player. */
    private static final class ImportError extends Exception {
        ImportError(String message) { super(message); }
    }

    private static final class Picked {
        final Uri uri;
        final String name;
        Picked(Uri uri, String name) { this.uri = uri; this.name = name == null ? "" : name; }
        boolean hasExtension(String ext) { return name.toLowerCase(Locale.ROOT).endsWith(ext); }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        cleanUpOldStorage();

        File discImage = getImportedDiscImage();
        if (checkDisc(discImage) == null) {
            launchGame();
            return;
        }

        buildImportView(discImage.exists());
    }

    private File getStorageRoot() {
        File root = getExternalFilesDir(null);
        return (root != null) ? root : getFilesDir();
    }

    private File getAssetDirectory() {
        return new File(getStorageRoot(), "assets");
    }

    private File getImportedDiscImage() {
        return new File(getAssetDirectory(), TARGET_NAME);
    }

    // ---------------------------------------------------------------------------------------
    // Cleanup of what older versions left behind
    // ---------------------------------------------------------------------------------------

    /**
     * Always: removes interrupted-import temporaries. Once per storage layout: removes the copies
     * made by the old in-game picker (original file names under {@code getFilesDir()/assets}),
     * its stored folder path and persisted document permissions. A valid {@code ctr-u.bin} found
     * there is moved to the current location first, so nobody has to import again.
     */
    private void cleanUpOldStorage() {
        File assets = getAssetDirectory();
        deleteQuietly(new File(assets, TEMP_BIN));
        deleteQuietly(new File(assets, TEMP_CHD));

        SharedPreferences prefs = getSharedPreferences(PREFS, MODE_PRIVATE);
        if (prefs.getInt(KEY_LAYOUT, 0) >= STORAGE_LAYOUT) {
            return;
        }

        try {
            File legacyAssets = new File(getFilesDir(), "assets");
            File legacyDisc = new File(legacyAssets, TARGET_NAME);
            File current = getImportedDiscImage();
            if (!legacyAssets.getAbsolutePath().equals(assets.getAbsolutePath())) {
                if (checkDisc(current) != null && checkDisc(legacyDisc) == null) {
                    moveFile(legacyDisc, current);
                }
                deleteRecursively(legacyAssets);
            }

            // Leftovers in the current folder that the game never reads (copies under other names).
            File[] files = assets.listFiles();
            if (files != null) {
                for (File f : files) {
                    String n = f.getName().toLowerCase(Locale.ROOT);
                    if (f.isFile() && !f.getName().equals(TARGET_NAME)
                            && (n.endsWith(".bin") || n.endsWith(".cue") || n.endsWith(".chd")
                                || n.endsWith(".iso") || n.endsWith(".img") || n.endsWith(".importing"))) {
                        deleteQuietly(f);
                    }
                }
            }

            getSharedPreferences(LEGACY_PREFS, MODE_PRIVATE).edit().clear().commit();
            deleteQuietly(new File(new File(getApplicationInfo().dataDir, "shared_prefs"), LEGACY_PREFS + ".xml"));

            for (UriPermission permission : getContentResolver().getPersistedUriPermissions()) {
                try {
                    getContentResolver().releasePersistableUriPermission(permission.getUri(),
                            Intent.FLAG_GRANT_READ_URI_PERMISSION);
                } catch (Exception ignored) {
                }
            }
        } catch (Exception exception) {
            Log.w(TAG, "cleanup of old storage failed", exception);
        }

        prefs.edit().putInt(KEY_LAYOUT, STORAGE_LAYOUT).apply();
    }

    private static void deleteQuietly(File file) {
        if (file.exists() && !file.delete()) {
            Log.w(TAG, "could not delete " + file);
        }
    }

    private static void deleteRecursively(File file) {
        File[] children = file.listFiles();
        if (children != null) {
            for (File child : children) {
                deleteRecursively(child);
            }
        }
        deleteQuietly(file);
    }

    /** rename, or copy + delete when the two folders are on different filesystems. */
    private static void moveFile(File from, File to) throws IOException {
        File parent = to.getParentFile();
        if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
            throw new IOException("Could not create " + parent);
        }
        if (from.renameTo(to)) {
            return;
        }
        File temp = new File(parent, TEMP_BIN);
        try (InputStream in = new FileInputStream(from); FileOutputStream out = new FileOutputStream(temp)) {
            byte[] buffer = new byte[COPY_BUFFER_SIZE];
            int read;
            while ((read = in.read(buffer)) != -1) {
                out.write(buffer, 0, read);
            }
            out.getFD().sync();
        } catch (IOException exception) {
            temp.delete();
            throw exception;
        }
        if (!temp.renameTo(to)) {
            temp.delete();
            throw new IOException("Could not move the disc image");
        }
        from.delete();
    }

    // ---------------------------------------------------------------------------------------
    // UI
    // ---------------------------------------------------------------------------------------

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private TextView makeText(String text, float size, int color) {
        TextView view = new TextView(this);
        view.setText(text);
        view.setTextColor(color);
        view.setTextSize(size);
        view.setGravity(Gravity.CENTER);
        view.setMaxWidth(dp(720));
        return view;
    }

    private void buildImportView(boolean invalidExistingImage) {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        root.setPadding(dp(32), dp(24), dp(32), dp(24));
        root.setBackgroundColor(Color.rgb(18, 18, 18));

        TextView title = makeText(getString(R.string.setup_title), 30.0f, Color.WHITE);
        LinearLayout.LayoutParams titleParams = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT,
                LinearLayout.LayoutParams.WRAP_CONTENT);
        titleParams.bottomMargin = dp(18);
        root.addView(title, titleParams);

        TextView instructions = makeText(
                getString(R.string.setup_instructions),
                17.0f,
                Color.LTGRAY);
        LinearLayout.LayoutParams instructionsParams = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT,
                LinearLayout.LayoutParams.WRAP_CONTENT);
        instructionsParams.bottomMargin = dp(20);
        root.addView(instructions, instructionsParams);

        statusText = makeText(
                getString(invalidExistingImage ? R.string.setup_invalid_disc : R.string.setup_no_disc),
                15.0f,
                invalidExistingImage ? Color.rgb(255, 160, 122) : Color.LTGRAY);
        LinearLayout.LayoutParams statusParams = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT,
                LinearLayout.LayoutParams.WRAP_CONTENT);
        statusParams.bottomMargin = dp(16);
        root.addView(statusText, statusParams);

        importProgress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        importProgress.setMax(100);
        importProgress.setVisibility(View.GONE);
        LinearLayout.LayoutParams progressParams = new LinearLayout.LayoutParams(dp(420), dp(12));
        progressParams.bottomMargin = dp(18);
        root.addView(importProgress, progressParams);

        importButton = new Button(this);
        importButton.setText(invalidExistingImage ? R.string.setup_replace_disc : R.string.setup_select_disc);
        importButton.setMinHeight(dp(48));
        importButton.setOnClickListener(view -> selectDiscImage());
        root.addView(importButton);

        setContentView(root);
    }

    private void selectDiscImage() {
        if (importInProgress) {
            return;
        }

        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        // .cue + .bin are picked together; a single .bin or .chd works too.
        intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        startActivityForResult(intent, REQUEST_DISC_IMAGE);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);

        if ((requestCode != REQUEST_DISC_IMAGE) || (resultCode != RESULT_OK) || (data == null)) {
            return;
        }

        List<Uri> uris = new ArrayList<>();
        ClipData clip = data.getClipData();
        if (clip != null) {
            for (int i = 0; i < clip.getItemCount(); i++) {
                Uri uri = clip.getItemAt(i).getUri();
                if (uri != null) uris.add(uri);
            }
        } else if (data.getData() != null) {
            uris.add(data.getData());
        }
        if (!uris.isEmpty()) {
            importDiscImage(uris);
        }
    }

    private void updateProgress(int textRes, int progress) {
        importProgress.setIndeterminate(false);
        importProgress.setProgress(progress);
        statusText.setText(getString(textRes, progress));
    }

    private void showImportError(String error) {
        importInProgress = false;
        importProgress.setVisibility(View.GONE);
        importButton.setEnabled(true);
        importButton.setText(R.string.setup_select_another_disc);
        statusText.setText(error);
        statusText.setTextColor(Color.rgb(255, 160, 122));
    }

    // ---------------------------------------------------------------------------------------
    // Import
    // ---------------------------------------------------------------------------------------

    private void importDiscImage(List<Uri> uris) {
        importInProgress = true;
        importButton.setEnabled(false);
        importProgress.setIndeterminate(true);
        importProgress.setProgress(0);
        importProgress.setVisibility(View.VISIBLE);
        statusText.setText(R.string.setup_importing_disc);
        statusText.setTextColor(Color.LTGRAY);

        Thread worker = new Thread(() -> runImport(uris), "CTR disc import");
        worker.start();
    }

    private void runImport(List<Uri> uris) {
        File assets = getAssetDirectory();
        File tempBin = new File(assets, TEMP_BIN);
        File tempChd = new File(assets, TEMP_CHD);

        try {
            if (!assets.isDirectory() && !assets.mkdirs()) {
                throw new ImportError(getString(R.string.error_storage));
            }
            deleteQuietly(tempBin);
            deleteQuietly(tempChd);

            List<Picked> picked = new ArrayList<>();
            for (Uri uri : uris) {
                picked.add(new Picked(uri, queryName(uri)));
            }

            Picked chd = null;
            Picked cue = null;
            Picked bin = null;
            for (Picked p : picked) {
                if (chd == null && p.hasExtension(".chd")) chd = p;
                else if (cue == null && p.hasExtension(".cue")) cue = p;
                else if (bin == null && p.hasExtension(".bin")) bin = p;
            }

            if (chd != null) {
                if (!Chd.available()) {
                    throw new ImportError(getString(R.string.error_chd_unsupported));
                }
                copyUri(chd.uri, tempChd);
                runOnUiThread(() -> updateProgress(R.string.setup_converting_disc, 0));
                int rc = Chd.toBin(tempChd, tempBin, percent ->
                        runOnUiThread(() -> updateProgress(R.string.setup_converting_disc, percent)));
                deleteQuietly(tempChd);
                if (rc == -3) throw new ImportError(getString(R.string.error_chd_cooked));
                if (rc != 0) throw new ImportError(getString(R.string.error_chd_failed, rc));
            } else {
                Picked source;
                if (cue != null) {
                    // The .cue only names the data track; use the picked file with that name.
                    String track = cueDataTrack(cue.uri);
                    source = null;
                    for (Picked p : picked) {
                        if (p != cue && track != null && p.name.equalsIgnoreCase(track)) source = p;
                    }
                    if (source == null) throw new ImportError(getString(R.string.error_cue_alone));
                } else {
                    source = (bin != null) ? bin : picked.get(0);
                }
                copyUri(source.uri, tempBin);
            }

            String problem = checkDisc(tempBin);
            if (problem != null) {
                throw new ImportError(problem);
            }

            File destination = getImportedDiscImage();
            if (destination.exists() && !destination.delete()) {
                throw new ImportError(getString(R.string.error_storage));
            }
            if (!tempBin.renameTo(destination)) {
                throw new ImportError(getString(R.string.error_storage));
            }

            runOnUiThread(() -> {
                statusText.setText(R.string.setup_starting_game);
                launchGame();
            });
        } catch (Exception exception) {
            deleteQuietly(tempBin);
            deleteQuietly(tempChd);
            Log.w(TAG, "import failed", exception);
            String detail;
            if (exception instanceof ImportError) {
                detail = exception.getMessage();
            } else if (exception instanceof IOException) {
                detail = getString(R.string.error_storage) + " (" + exception.getMessage() + ")";
            } else {
                detail = exception.getClass().getSimpleName() + ": " + exception.getMessage();
            }
            String error = detail;
            runOnUiThread(() -> showImportError(error));
        }
    }

    private String queryName(Uri uri) {
        try (Cursor cursor = getContentResolver().query(uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if ((cursor != null) && cursor.moveToFirst() && !cursor.isNull(0)) {
                return cursor.getString(0);
            }
        } catch (Exception ignored) {
        }
        String path = uri.getLastPathSegment();
        if (path == null) return "";
        int slash = Math.max(path.lastIndexOf('/'), path.lastIndexOf(':'));
        return (slash >= 0) ? path.substring(slash + 1) : path;
    }

    private long querySize(Uri uri) {
        try (Cursor cursor = getContentResolver().query(uri, new String[] {OpenableColumns.SIZE}, null, null, null)) {
            if ((cursor != null) && cursor.moveToFirst() && !cursor.isNull(0)) {
                return cursor.getLong(0);
            }
        } catch (Exception ignored) {
        }
        return -1;
    }

    /** First FILE "x.bin" BINARY entry of a .cue (file name only), or null. */
    private String cueDataTrack(Uri cue) {
        Pattern file = Pattern.compile("^\\s*FILE\\s+\"?(.+?)\"?\\s+(BINARY|MOTOROLA|WAVE|MP3)\\s*$", Pattern.CASE_INSENSITIVE);
        try (InputStream in = getContentResolver().openInputStream(cue)) {
            if (in == null) return null;
            BufferedReader reader = new BufferedReader(new InputStreamReader(in, StandardCharsets.UTF_8));
            String line;
            int lines = 0;
            while ((line = reader.readLine()) != null && lines++ < 1000) {
                Matcher m = file.matcher(line);
                if (m.find()) {
                    return new File(m.group(1).replace('\\', '/')).getName();
                }
            }
        } catch (IOException ignored) {
        }
        return null;
    }

    private void copyUri(Uri uri, File destination) throws IOException {
        long sourceSize = querySize(uri);
        ContentResolver resolver = getContentResolver();
        try (InputStream input = resolver.openInputStream(uri);
             FileOutputStream output = new FileOutputStream(destination)) {
            if (input == null) {
                throw new IOException("The selected file could not be opened");
            }

            byte[] buffer = new byte[COPY_BUFFER_SIZE];
            long copied = 0;
            int lastProgress = -1;
            int read;

            while ((read = input.read(buffer)) != -1) {
                if (read == 0) {
                    continue;
                }
                output.write(buffer, 0, read);
                copied += read;

                if (sourceSize > 0) {
                    int progress = (int)Math.min(100, copied * 100 / sourceSize);
                    if (progress != lastProgress) {
                        lastProgress = progress;
                        int shown = progress;
                        runOnUiThread(() -> updateProgress(R.string.setup_import_progress, shown));
                    }
                }
            }

            output.getFD().sync();
        }
    }

    // ---------------------------------------------------------------------------------------
    // Disc check (same contract as the watch and the desktop importer)
    // ---------------------------------------------------------------------------------------

    /** null when image is a raw Crash Team Racing NTSC-U disc, else a message for the player. */
    private String checkDisc(File image) {
        if (!image.isFile()) {
            return getString(R.string.setup_no_disc);
        }
        long length = image.length();
        try (RandomAccessFile file = new RandomAccessFile(image, "r")) {
            if (length >= (long)(PVD_LBA + 1) * RAW_SECTOR_SIZE && (length % RAW_SECTOR_SIZE) == 0) {
                byte[] sector = new byte[RAW_SECTOR_SIZE];
                file.seek((long)PVD_LBA * RAW_SECTOR_SIZE);
                file.readFully(sector);
                if (isRawMode2(sector) && isPvd(sector, FORM1_DATA_OFFSET)) {
                    String boot = bootExe(file, sector);
                    return BOOT_EXE.equals(boot)
                            ? null
                            : getString(R.string.error_wrong_game, boot == null ? "?" : boot);
                }
            }
            if (length >= (long)(PVD_LBA + 1) * 2048) {
                byte[] cooked = new byte[8];
                file.seek((long)PVD_LBA * 2048);
                file.readFully(cooked);
                if (isPvd(cooked, 0)) {
                    return getString(R.string.error_cooked_iso);
                }
            }
        } catch (IOException exception) {
            return getString(R.string.error_not_ps1);
        }
        return getString(R.string.error_not_ps1);
    }

    private static boolean isRawMode2(byte[] sector) {
        if ((sector[0] != 0) || (sector[11] != 0) || (sector[15] != 2)) {
            return false;
        }
        for (int i = 1; i < 11; i++) {
            if ((sector[i] & 0xff) != 0xff) {
                return false;
            }
        }
        return true;
    }

    private static boolean isPvd(byte[] b, int o) {
        return (b[o] == 1) && (b[o + 1] == 'C') && (b[o + 2] == 'D') && (b[o + 3] == '0')
                && (b[o + 4] == '0') && (b[o + 5] == '1') && (b[o + 6] == 1);
    }

    /** Boot executable named by SYSTEM.CNF (e.g. "SCUS_944.26"), or null. */
    private static String bootExe(RandomAccessFile file, byte[] pvdSector) throws IOException {
        int rootLba = le32(pvdSector, FORM1_DATA_OFFSET + 156 + 2);
        int rootLen = le32(pvdSector, FORM1_DATA_OFFSET + 156 + 10);
        int sectors = Math.max(1, Math.min(16, (rootLen + 2047) / 2048));
        for (int s = 0; s < sectors; s++) {
            byte[] dir = readData(file, rootLba + s);
            int p = 0;
            while (p + 33 < 2048) {
                int len = dir[p] & 0xff;
                if (len == 0) break;
                int nameLen = dir[p + 32] & 0xff;
                String name = new String(dir, p + 33, Math.min(nameLen, 2048 - p - 33), StandardCharsets.US_ASCII);
                if (name.toUpperCase(Locale.ROOT).startsWith("SYSTEM.CNF")) {
                    byte[] cnf = readData(file, le32(dir, p + 2));
                    Matcher m = Pattern.compile("BOOT\\s*=\\s*cdrom:\\\\?([A-Za-z0-9_.]+)", Pattern.CASE_INSENSITIVE)
                            .matcher(new String(cnf, StandardCharsets.US_ASCII));
                    return m.find() ? m.group(1).toUpperCase(Locale.ROOT) : null;
                }
                p += len;
            }
        }
        return null;
    }

    private static byte[] readData(RandomAccessFile file, int lba) throws IOException {
        byte[] data = new byte[2048];
        file.seek((long)lba * RAW_SECTOR_SIZE + FORM1_DATA_OFFSET);
        file.readFully(data);
        return data;
    }

    private static int le32(byte[] b, int o) {
        return (b[o] & 0xff) | (b[o + 1] & 0xff) << 8 | (b[o + 2] & 0xff) << 16 | (b[o + 3] & 0xff) << 24;
    }

    private void launchGame() {
        Intent intent = new Intent(this, CTRNativeActivity.class);
        startActivity(intent);
        finish();
    }
}
