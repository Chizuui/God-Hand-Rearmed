package io.github.god_hand_rearmed.ghr;

import android.Manifest;
import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.media.MediaScannerConnection;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.ParcelFileDescriptor;
import android.os.StatFs;
import android.provider.OpenableColumns;
import android.provider.Settings;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Locale;
import java.util.zip.CRC32;

// The launcher icon's activity, before the game (GHRActivity): asks for All files access, so the play folder can be
// /sdcard/GodHand (kept when the app is uninstalled, reachable from any file manager); moves an older install's play
// folder (/sdcard/Android/data/<package>/files) there; and, while the play folder's game/ holds no disc image, has the
// player pick one, copied into game/. Then it starts the game and goes. Each step shows only when it has work to do.
public class SetupActivity extends Activity {
    private static final int PICK_DISC = 1;
    private static final int ASK_ACCESS = 2;

    private LinearLayout layout;
    private boolean busy; // a move or copy is running on its thread: onResume leaves the screen alone
    private boolean reporting; // the crash report's dialogs or share sheet are up: onResume after them goes on
    private File replacing; // a disc image that failed the check, deleted once the one picked to replace it is copied

    // The retail USA image as Redump lists it (DISC_HASHES.md; kRetailImageCrc32 in src/kamite/game_disc.h).
    private static final long RETAIL_SIZE = 1567686656L;
    private static final long RETAIL_CRC = 0x07220AD2L;

    // The play folder (KAMITE_HOME, set by GHRActivity): /sdcard/GodHand with All files access, the app's own external
    // folder (no permission needed) without it.
    static File home(Context context) {
        return hasAccess(context) ? new File(Environment.getExternalStorageDirectory(), "GodHand") : context.getExternalFilesDir(null);
    }

    static boolean hasAccess(Context context) {
        if (Build.VERSION.SDK_INT >= 30)
            return Environment.isExternalStorageManager();
        // Android 10: the old permission, with requestLegacyExternalStorage in the manifest
        return context.checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        BugReport.catchCrashes(this);
        layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setGravity(Gravity.CENTER);
        int pad = (int) (32 * getResources().getDisplayMetrics().density);
        layout.setPadding(pad, pad, pad, pad);
        setContentView(layout);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (busy)
            return;
        final long crash = reporting ? 0 : BugReport.unreportedCrash(this);
        if (crash != 0) {
            reporting = true;
            BugReport.offerAfterCrash(this, crash, () -> {
                reporting = false;
                next();
            });
            return;
        }
        if (reporting)
            reporting = false; // back from the share sheet
        next();
    }

    private void next() {
        if (!hasAccess(this) && !getPreferences(MODE_PRIVATE).getBoolean("skipAccess", false)) {
            show("God Hand: Rearmed keeps its files (the disc image, saves, settings, mods) in a GodHand folder on your "
                 + "phone's storage, where they stay when the app is uninstalled. Allow All files access for that.",
                 "Allow access", this::askAccess,
                 "Keep the files in the app's folder", () -> {
                     getPreferences(MODE_PRIVATE).edit().putBoolean("skipAccess", true).apply();
                     next();
                 });
            return;
        }
        final File home = home(this);
        final File old = getExternalFilesDir(null);
        String[] leftovers = old == null || old.equals(home) ? null : old.list();
        if (leftovers != null && leftovers.length > 0) {
            work("Moving your files to " + home + "…", () -> moveTree(old, home));
            return;
        }
        hideFromGallery(home);
        if (!hasDisc(new File(home, "game"))) {
            show("Choose your God Hand disc image (USA, SLUS-21503; .iso or .chd). It is copied into " + new File(home, "game")
                 + ".", "Choose disc image", this::pickDisc, null, null);
            return;
        }
        // Each .iso's CRC once per copy, before the game: a damaged copy (testers, Dec 11 2026: a block near 1 GB read
        // wrong, the retail boot ELF intact) booted to a black screen or stopped, with nothing to say why.
        final File game = new File(home, "game");
        final File unchecked = uncheckedIso(game);
        if (unchecked != null) {
            work("Checking " + unchecked.getName() + "…", () -> checkIso(unchecked, this::progress));
            return;
        }
        final File bad = badIso(game);
        if (bad != null) {
            show(bad.getName() + " is not the retail USA disc image (" + discCheck(bad).split(" ")[2] + "; the retail one is "
                 + String.format(Locale.ROOT, "%08x", RETAIL_CRC) + ", " + mb(RETAIL_SIZE) + "). A damaged copy plays a black "
                 + "screen or stops. Copy the .iso again.",
                 "Replace it", () -> {
                     replacing = bad;
                     pickDisc();
                 },
                 "Play anyway", () -> {
                     getPreferences(MODE_PRIVATE).edit().putBoolean("playAnyway:" + bad.getPath(), true).apply();
                     next();
                 });
            return;
        }
        startActivity(new Intent(this, GHRActivity.class));
        finish();
    }

    // "<size> <lastModified> <crc>" of a checked .iso, "" when this copy has not been checked.
    private String discCheck(File iso) {
        final String stored = getPreferences(MODE_PRIVATE).getString("disc:" + iso.getPath(), "");
        return stored.startsWith(iso.length() + " " + iso.lastModified() + " ") ? stored : "";
    }

    private File uncheckedIso(File game) {
        for (File file : discs(game))
            if (file.getName().toLowerCase(Locale.ROOT).endsWith(".iso") && discCheck(file).isEmpty())
                return file;
        return null;
    }

    private File badIso(File game) {
        final String retail = RETAIL_SIZE + " ";
        for (File file : discs(game)) {
            final String check = discCheck(file);
            if (check.isEmpty() || getPreferences(MODE_PRIVATE).getBoolean("playAnyway:" + file.getPath(), false))
                continue;
            if (!(check.startsWith(retail) && check.endsWith(String.format(Locale.ROOT, " %08x", RETAIL_CRC))))
                return file;
        }
        return null;
    }

    private void checkIso(File iso, Progress progress) throws IOException {
        final CRC32 crc = new CRC32();
        final byte[] buffer = new byte[1 << 20];
        final long size = iso.length();
        long done = 0, shown = 0;
        try (InputStream in = new FileInputStream(iso)) {
            for (int n; (n = in.read(buffer)) > 0;) {
                crc.update(buffer, 0, n);
                done += n;
                if (done - shown >= (64 << 20)) {
                    shown = done;
                    progress.show("Checking " + iso.getName() + "…\n" + mb(done) + " of " + mb(size));
                }
            }
        }
        getPreferences(MODE_PRIVATE).edit()
            .putString("disc:" + iso.getPath(), size + " " + iso.lastModified() + " " + String.format(Locale.ROOT, "%08x", crc.getValue()))
            .remove("playAnyway:" + iso.getPath())
            .apply();
    }

    private static File[] discs(File folder) {
        final File[] files = folder.listFiles((dir, name) -> isDiscName(name));
        return files != null ? files : new File[0];
    }

    // The play folder's pictures (the resources' textures and art, the reports' screenshots) out of the phone's gallery:
    // a .nomedia in it, and a scan once so what the gallery already listed goes from it.
    private void hideFromGallery(File home) {
        final File marker = new File(home, ".nomedia");
        if (marker.exists() || !home.isDirectory())
            return;
        try {
            if (!marker.createNewFile())
                return;
        } catch (IOException e) {
            return;
        }
        MediaScannerConnection.scanFile(this, new String[] {home.getPath(), marker.getPath()}, null, null);
    }

    private void askAccess() {
        if (Build.VERSION.SDK_INT >= 30) {
            try {
                startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + getPackageName())));
            } catch (Exception noSuchScreen) {
                startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
            }
        } else {
            requestPermissions(new String[] {Manifest.permission.WRITE_EXTERNAL_STORAGE}, ASK_ACCESS);
        }
    }

    private void pickDisc() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*"); // providers name .iso / .chd with no one MIME type
        startActivityForResult(intent, PICK_DISC);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK_DISC || result != RESULT_OK || data == null || data.getData() == null)
            return;
        final Uri uri = data.getData();
        final String name = displayName(this, uri, "GodHand.iso");
        if (!isDiscName(name)) {
            show("“" + name + "” is not a disc image: choose the .iso or .chd file.", "Choose disc image", this::pickDisc, null, null);
            return;
        }
        final File target = new File(new File(home(this), "game"), name);
        final File old = replacing;
        replacing = null;
        work("Copying " + name + "…", () -> {
            copy(this, uri, target, this::progress);
            if (old != null && !old.equals(target))
                old.delete(); // the player chose to replace it, and its replacement is whole
        });
    }

    // A picked file's name (its provider's DISPLAY_NAME), `fallback` when it gives none.
    static String displayName(Context context, Uri uri, String fallback) {
        try (Cursor cursor = context.getContentResolver().query(uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (cursor != null && cursor.moveToFirst() && cursor.getString(0) != null)
                return new File(cursor.getString(0)).getName();
        } catch (Exception ignored) {
        }
        return fallback;
    }

    // A picked file (`uri`) into `target`, after a check that it fits. `progress` may be null.
    static void copy(Context context, Uri uri, File target, Progress progress) throws IOException {
        target.getParentFile().mkdirs();
        try (ParcelFileDescriptor fd = context.getContentResolver().openFileDescriptor(uri, "r")) {
            if (fd == null)
                throw new IOException("the file could not be opened");
            long size = fd.getStatSize();
            if (size > 0 && new StatFs(target.getParent()).getAvailableBytes() < size)
                throw new IOException("not enough free space (" + mb(size) + " needed)");
            try (InputStream in = new FileInputStream(fd.getFileDescriptor())) {
                copy(in, target, size, progress);
            }
        }
    }

    interface Progress { void show(String text); }

    // Runs `job` on its own thread with `title` showing; then the next step, or the error with a retry.
    private interface Job { void run() throws IOException; }

    private void work(final String title, final Job job) {
        busy = true;
        show(title, null, null, null, null);
        new Thread(() -> {
            String error = null;
            try {
                job.run();
            } catch (IOException e) {
                error = e.getMessage();
            }
            final String failed = error;
            runOnUiThread(() -> {
                busy = false;
                if (failed == null)
                    next();
                else
                    show(title + "\n\nFailed: " + failed, "Try again", this::next, null, null);
            });
        }).start();
    }

    private void progress(final String text) {
        runOnUiThread(() -> {
            if (layout.getChildCount() > 0 && layout.getChildAt(0) instanceof TextView)
                ((TextView) layout.getChildAt(0)).setText(text);
        });
    }

    // `src` into `dst`, merged into what is there: a rename when it can be (same storage), else a copy and then the
    // original deleted. An original is deleted only once its copy is whole.
    private void moveTree(File src, File dst) throws IOException {
        if (src.isDirectory()) {
            if (!dst.exists() && src.renameTo(dst))
                return;
            if (!dst.isDirectory() && !dst.mkdirs())
                throw new IOException("could not make " + dst);
            File[] children = src.listFiles();
            if (children != null)
                for (File child : children)
                    moveTree(child, new File(dst, child.getName()));
            src.delete(); // fails (keeps it) while anything is left in it
            return;
        }
        if (dst.exists() && !replaceWithOld(src, dst))
            return;
        if (src.renameTo(dst))
            return;
        try (InputStream in = new FileInputStream(src)) {
            copy(in, dst, src.length(), this::progress);
        }
        if (!src.delete())
            throw new IOException("could not delete " + src);
    }

    // Moving an older install's play folder: `old` (in the app's folder) meets `existing`, a file of the same name
    // already in the GodHand folder. The newer one wins: true moves `old` over it; an older `old` is deleted (else it
    // would stay in the app's folder and the move would come back to it at every start).
    private boolean replaceWithOld(File old, File existing) {
        if (old.lastModified() > existing.lastModified())
            return true;
        old.delete();
        return false;
    }

    // `in` into `target` through target.part, renamed over target once whole: a cut-short copy leaves no half file
    // under the real name.
    private static void copy(InputStream in, File target, long size, Progress progress) throws IOException {
        File part = new File(target.getPath() + ".part");
        byte[] buffer = new byte[1 << 20];
        long done = 0, shown = 0;
        try (OutputStream out = new FileOutputStream(part)) {
            for (int n; (n = in.read(buffer)) > 0;) {
                out.write(buffer, 0, n);
                done += n;
                if (progress != null && done - shown >= (16 << 20)) {
                    shown = done;
                    progress.show(target.getName() + "\n" + mb(done) + (size > 0 ? " of " + mb(size) : ""));
                }
            }
        } catch (IOException e) {
            part.delete();
            throw e;
        }
        if (size > 0 && done != size) {
            part.delete();
            throw new IOException(target.getName() + ": copied " + done + " of " + size + " bytes");
        }
        target.delete();
        if (!part.renameTo(target))
            throw new IOException("could not rename " + part);
    }

    private static boolean hasDisc(File folder) {
        String[] names = folder.list();
        if (names != null)
            for (String name : names)
                if (isDiscName(name))
                    return true;
        return false;
    }

    // The extensions the game reads (PS2DiscImageFile::hasImageExtension); it checks the disc itself at start.
    private static boolean isDiscName(String name) {
        String lower = name.toLowerCase(Locale.ROOT);
        return lower.endsWith(".iso") || lower.endsWith(".chd");
    }

    private static String mb(long bytes) {
        return (bytes >> 20) + " MB";
    }

    private void show(String text, String first, final Runnable onFirst, String second, final Runnable onSecond) {
        layout.removeAllViews();
        TextView view = new TextView(this);
        view.setText(text);
        view.setTextSize(18);
        view.setGravity(Gravity.CENTER);
        layout.addView(view);
        for (int i = 0; i < 2; ++i) {
            String label = i == 0 ? first : second;
            final Runnable action = i == 0 ? onFirst : onSecond;
            if (label == null)
                continue;
            Button button = new Button(this);
            button.setText(label);
            button.setOnClickListener(v -> action.run());
            layout.addView(button);
        }
    }
}
