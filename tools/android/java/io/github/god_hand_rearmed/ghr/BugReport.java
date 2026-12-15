package io.github.god_hand_rearmed.ghr;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.AlertDialog;
import android.app.ApplicationExitInfo;
import android.content.ClipData;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.graphics.Bitmap;
import android.net.Uri;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.os.StatFs;
import android.util.DisplayMetrics;
import android.view.PixelCopy;
import android.view.SurfaceView;
import android.widget.EditText;
import android.widget.Toast;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

// The REPORT button (GHRActivity): a note from the tester, then everything needed to look into a bug zipped into
// <play folder>/reports/GHR-report-<time>.zip and sent to the developers' report server (tools/report-server; its
// address and upload key are ReportServer's, build constants). Offline, refused, or a build without a server: the
// system's share sheet instead (ReportProvider serves the zip).
final class BugReport {
    private BugReport() {}

    // The play folder's files that go in, by their path under it. The last three runs' logs: a crash ends a run, and the
    // tester sends the report from the next one (main.cpp's rotateLog keeps kamite.1.log .. kamite.4.log).
    private static final String[] FILES = {
        "logs/kamite.log", "logs/kamite.1.log", "logs/kamite.2.log", "logs/dll_loads.csv", "logs/java_crash.txt",
        "logs/profile.txt", // [Runtime] KAMITE_PROFILE's sample counts (sampling_profiler.cpp)
        "GHR.ini", "controls.ini", "touch_layout.ini",
        // The pipelines this phone built in play (GSWarmList.h's learned lists, a few KB): merged into
        // resources/gs_warm/*.bin by tools/gs/warm_merge.py, the next build warms them at the boot of every phone with
        // the same GPU tag instead of skipping draws while they compile.
        "shadercache_pcsx2/ghr_warm_vulkan.bin", "shadercache_pcsx2/ghr_warm_native.bin",
    };
    // The game's RAM dumps (an unknown function, a timeout): 32 MB each, so only one from the last day.
    private static final String[] DUMPS = {"logs/missing_ram.bin", "logs/timeout_ram.bin"};
    private static final long DAY_MS = 24L * 60 * 60 * 1000;

    // A crash of the app's Java (the setup screen, SDL's activity) into <play folder>/logs/java_crash.txt for the next
    // report, then the system's own handler (its "stopped" dialog). Once per process.
    private static boolean handling;
    static synchronized void catchCrashes(Context context) {
        if (handling)
            return;
        handling = true;
        final Context app = context.getApplicationContext();
        final Thread.UncaughtExceptionHandler system = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, error) -> {
            try {
                final File logs = new File(SetupActivity.home(app), "logs");
                logs.mkdirs();
                try (java.io.PrintWriter out = new java.io.PrintWriter(new FileOutputStream(new File(logs, "java_crash.txt")))) {
                    out.println(new Date() + " on thread " + thread.getName() + ", " + Build.MANUFACTURER + " " + Build.MODEL
                                + ", Android " + Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + ")");
                    error.printStackTrace(out);
                }
            } catch (Throwable ignored) {
            }
            if (system != null)
                system.uncaughtException(thread, error);
        });
    }

    // One of the app's last runs ended in a crash (Java or native) or "not responding" not offered yet: its time, else 0.
    // The last five, not the last one: an update's install (the tester installing a fixed APK) ends a run after it.
    static long unreportedCrash(Context context) {
        if (Build.VERSION.SDK_INT < 30)
            return 0;
        final ActivityManager am = (ActivityManager) context.getSystemService(Context.ACTIVITY_SERVICE);
        final long seen = context.getSharedPreferences("report", Context.MODE_PRIVATE).getLong("crashSeen", 0);
        for (ApplicationExitInfo e : am.getHistoricalProcessExitReasons(null, 0, 5)) { // newest first
            if (e.getTimestamp() <= seen)
                break;
            final int r = e.getReason();
            if (r == ApplicationExitInfo.REASON_CRASH || r == ApplicationExitInfo.REASON_CRASH_NATIVE || r == ApplicationExitInfo.REASON_ANR)
                return e.getTimestamp();
        }
        return 0;
    }

    // The next start after a crash (SetupActivity): offer a report before the game starts; `then` goes on either way.
    static void offerAfterCrash(Activity activity, long when, Runnable then) {
        activity.getSharedPreferences("report", Context.MODE_PRIVATE).edit().putLong("crashSeen", when).apply();
        new AlertDialog.Builder(activity)
            .setTitle("The game closed with an error")
            .setMessage("Send a bug report so it can be fixed? It has the logs of that run.")
            .setPositiveButton("Make report", (dialog, which) -> askNote(activity, null, then))
            .setNegativeButton("Not now", (dialog, which) -> then.run())
            .setOnCancelListener(dialog -> then.run())
            .show();
    }

    // The game's picture as the button was pressed (PixelCopy: the Vulkan surface, which a view's drawing misses), then
    // the note. No picture (the surface not there, a copy that failed): the report goes without one.
    static void ask(Activity activity, SurfaceView surface) {
        final int w = surface != null ? surface.getWidth() : 0, h = surface != null ? surface.getHeight() : 0;
        if (w <= 0 || h <= 0 || !surface.getHolder().getSurface().isValid()) {
            askNote(activity, null, null);
            return;
        }
        final Bitmap picture = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        try {
            PixelCopy.request(surface, picture, result -> {
                if (result != PixelCopy.SUCCESS) {
                    askNote(activity, null, null);
                    return;
                }
                // JPEG on this thread: a 1080p PNG takes a second; this is a tenth of that and a tenth of the size.
                final java.io.ByteArrayOutputStream jpeg = new java.io.ByteArrayOutputStream();
                picture.compress(Bitmap.CompressFormat.JPEG, 90, jpeg);
                picture.recycle();
                askNote(activity, jpeg.toByteArray(), null);
            }, new Handler(Looper.getMainLooper()));
        } catch (IllegalArgumentException e) {
            askNote(activity, null, null);
        }
    }

    // `then` (may be null): runs when no share sheet comes (Cancel, a report sent or that failed); after the share sheet
    // the activity's onResume goes on. A `then` is offerAfterCrash's: the server files that report as a crash.
    private static void askNote(Activity activity, byte[] screenshot, Runnable then) {
        final Runnable after = then != null ? then : () -> {};
        final EditText note = new EditText(activity);
        note.setHint("What happened? (where, what you did, what you saw)");
        note.setMinLines(3);
        new AlertDialog.Builder(activity)
            .setTitle("Bug report")
            .setMessage(ReportServer.URL.isEmpty()
                ? "The game's logs, settings, a screenshot and this phone's details are zipped into GodHand/reports "
                  + "and shared where you choose. No saves, no disc image."
                : "The game's logs, settings, a screenshot and this phone's details are zipped into GodHand/reports "
                  + "and sent over the internet to the GHR developers' report server, where only they can read them. "
                  + "No saves, no disc image.")
            .setView(note)
            .setPositiveButton(ReportServer.URL.isEmpty() ? "Make report" : "Send report",
                               (dialog, which) -> make(activity, note.getText().toString(), screenshot, after, then != null))
            .setNegativeButton("Cancel", (dialog, which) -> after.run())
            .setOnCancelListener(dialog -> after.run())
            .show();
    }

    private static void make(Activity activity, String note, byte[] screenshot, Runnable after, boolean crash) {
        final boolean send = !ReportServer.URL.isEmpty();
        Toast.makeText(activity, send ? "Making and sending the bug report…" : "Making the bug report…", Toast.LENGTH_SHORT).show();
        new Thread(() -> {
            File zip = null;
            String error = null, unsent = null;
            long id = 0;
            try {
                zip = write(activity, note, screenshot);
            } catch (IOException e) {
                error = e.getMessage();
            }
            if (zip != null && send) {
                try {
                    id = upload(zip, crash);
                } catch (IOException e) {
                    unsent = e.getMessage() != null ? e.getMessage() : e.toString();
                }
            }
            final File made = zip;
            final String failed = error, notSent = unsent;
            final long number = id;
            activity.runOnUiThread(() -> {
                final AlertDialog.Builder dialog = new AlertDialog.Builder(activity).setTitle("Bug report")
                    .setOnCancelListener(d -> after.run());
                if (failed != null)
                    dialog.setMessage("The report could not be made: " + failed)
                        .setPositiveButton("OK", (d, which) -> after.run()).show();
                else if (number > 0)
                    dialog.setMessage("Sent as report #" + number + ". Thank you!")
                        .setPositiveButton("OK", (d, which) -> after.run()).show();
                else if (notSent != null)
                    dialog.setMessage("The report could not be sent (" + notSent + "). It is kept in GodHand/reports: "
                                      + "share it another way?")
                        .setPositiveButton("Share", (d, which) -> share(activity, made))
                        .setNegativeButton("Not now", (d, which) -> after.run()).show();
                else
                    share(activity, made);
            });
        }, "BugReport").start();
    }

    // The zip to the report server (tools/report-server's POST /api/reports): the report's number, or an
    // IOException saying why not (offline, a timeout, the server's refusal: too big, too many).
    private static long upload(File zip, boolean crash) throws IOException {
        final HttpURLConnection c = (HttpURLConnection) new URL(ReportServer.URL + "/api/reports?kind=" + (crash ? "crash" : "bug")
                                                                + "&name=" + zip.getName()).openConnection();
        try {
            c.setConnectTimeout(15000);
            c.setReadTimeout(60000);
            c.setDoOutput(true);
            c.setFixedLengthStreamingMode(zip.length());
            c.setRequestProperty("Content-Type", "application/zip");
            c.setRequestProperty("X-Upload-Key", ReportServer.KEY);
            try (OutputStream out = c.getOutputStream(); InputStream in = new FileInputStream(zip)) {
                final byte[] buffer = new byte[65536];
                for (int n; (n = in.read(buffer)) > 0;)
                    out.write(buffer, 0, n);
            }
            final int code = c.getResponseCode();
            final java.io.ByteArrayOutputStream reply = new java.io.ByteArrayOutputStream();
            try (InputStream in = code < 400 ? c.getInputStream() : c.getErrorStream()) {
                final byte[] buffer = new byte[4096];
                for (int n; in != null && (n = in.read(buffer)) > 0;)
                    reply.write(buffer, 0, n);
            }
            JSONObject json;
            try {
                json = new JSONObject(reply.toString("UTF-8"));
            } catch (JSONException e) {
                json = new JSONObject();
            }
            if (code == 201 && json.optLong("id") > 0)
                return json.optLong("id");
            throw new IOException("the server said " + json.optString("error", "HTTP " + code));
        } finally {
            c.disconnect();
        }
    }

    private static File write(Context context, String note, byte[] screenshot) throws IOException {
        final File home = SetupActivity.home(context);
        final File dir = new File(home, "reports");
        if (!dir.isDirectory() && !dir.mkdirs())
            throw new IOException("cannot make " + dir);
        final String stamp = new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(new Date());
        final File zip = new File(dir, "GHR-report-" + stamp + ".zip");
        try (ZipOutputStream out = new ZipOutputStream(new FileOutputStream(zip))) {
            text(out, "note.txt", note.trim().isEmpty() ? "(no note)\n" : note.trim() + "\n");
            if (screenshot != null) {
                out.putNextEntry(new ZipEntry("screenshot.jpg"));
                out.write(screenshot);
                out.closeEntry();
            }
            text(out, "device.txt", device(context, home));
            text(out, "exits.txt", exits(context, out));
            text(out, "logcat.txt", logcat());
            for (String path : FILES)
                file(out, new File(home, path), path);
            for (String path : DUMPS) {
                final File dump = new File(home, path);
                if (dump.isFile() && System.currentTimeMillis() - dump.lastModified() < DAY_MS)
                    file(out, dump, path);
            }
            // An instrumented build's PGO profile (android_platform.cpp: pgo/ghr<signature>_0.profraw, every session
            // merged in): the tester sends it with the report, no adb needed. Mostly zero counters: it deflates well.
            final File[] profiles = new File(home, "pgo").listFiles((folder, name) -> name.endsWith(".profraw"));
            if (profiles != null)
                for (File profile : profiles)
                    file(out, profile, "pgo/" + profile.getName());
        }
        return zip;
    }

    // The phone, the app and how it is set up: what a log does not say.
    private static String device(Context context, File home) {
        final StringBuilder s = new StringBuilder();
        line(s, "made", new Date().toString());
        try {
            final PackageInfo p = context.getPackageManager().getPackageInfo(context.getPackageName(), 0);
            line(s, "app", p.versionName + " (" + p.versionCode + ")");
        } catch (Exception e) {
            line(s, "app", "? " + e);
        }
        line(s, "device", Build.MANUFACTURER + " " + Build.MODEL + " (" + Build.DEVICE + ")");
        if (Build.VERSION.SDK_INT >= 31)
            line(s, "soc", Build.SOC_MANUFACTURER + " " + Build.SOC_MODEL);
        line(s, "board", Build.BOARD + " / " + Build.HARDWARE);
        line(s, "android", Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + "), build " + Build.DISPLAY);
        line(s, "abis", String.join(",", Build.SUPPORTED_ABIS));
        line(s, "cores", String.valueOf(Runtime.getRuntime().availableProcessors()));
        final ActivityManager am = (ActivityManager) context.getSystemService(Context.ACTIVITY_SERVICE);
        final ActivityManager.MemoryInfo mem = new ActivityManager.MemoryInfo();
        am.getMemoryInfo(mem);
        line(s, "memory", (mem.totalMem >> 20) + " MB, " + (mem.availMem >> 20) + " MB free" + (mem.lowMemory ? " (low)" : ""));
        final StatFs fs = new StatFs(home.getPath());
        line(s, "storage", (fs.getAvailableBytes() >> 20) + " MB free of " + (fs.getTotalBytes() >> 20) + " MB");
        final PowerManager pm = (PowerManager) context.getSystemService(Context.POWER_SERVICE);
        line(s, "thermal", String.valueOf(pm.getCurrentThermalStatus()) + " (0 none .. 6 shutdown)");
        line(s, "battery saver", String.valueOf(pm.isPowerSaveMode()));
        final DisplayMetrics dm = context.getResources().getDisplayMetrics();
        line(s, "screen", dm.widthPixels + " x " + dm.heightPixels + ", " + dm.densityDpi + " dpi");
        line(s, "play folder", home.getPath());
        final File drivers = new File(home, "drivers");
        final String[] packs = drivers.list();
        line(s, "driver packs", packs == null || packs.length == 0 ? "none" : String.join(", ", packs));
        return s.toString();
    }

    // How the app's last runs ended (crash, out of memory, killed): the native crash's tombstone goes in beside.
    private static String exits(Context context, ZipOutputStream out) throws IOException {
        if (Build.VERSION.SDK_INT < 30)
            return "(Android 11 and up only)\n";
        final ActivityManager am = (ActivityManager) context.getSystemService(Context.ACTIVITY_SERVICE);
        final List<ApplicationExitInfo> list = am.getHistoricalProcessExitReasons(null, 0, 5);
        final StringBuilder s = new StringBuilder();
        int n = 0;
        for (ApplicationExitInfo e : list) {
            s.append(new Date(e.getTimestamp())).append("  reason ").append(e.getReason())
                .append(" (").append(reasonName(e.getReason())).append("), status ").append(e.getStatus())
                .append(", pss ").append(e.getPss() >> 10).append(" MB: ").append(e.getDescription()).append('\n');
            if (e.getReason() == ApplicationExitInfo.REASON_CRASH_NATIVE || e.getReason() == ApplicationExitInfo.REASON_ANR) {
                try (InputStream trace = e.getTraceInputStream()) {
                    if (trace != null)
                        copy(out, trace, "exit-" + (++n) + (e.getReason() == ApplicationExitInfo.REASON_ANR ? "-anr.txt" : "-tombstone.pb"));
                }
            }
        }
        return s.length() == 0 ? "(none recorded)\n" : s.toString();
    }

    private static String reasonName(int reason) {
        switch (reason) {
            case ApplicationExitInfo.REASON_EXIT_SELF: return "exited";
            case ApplicationExitInfo.REASON_SIGNALED: return "signal";
            case ApplicationExitInfo.REASON_LOW_MEMORY: return "low memory";
            case ApplicationExitInfo.REASON_CRASH: return "java crash";
            case ApplicationExitInfo.REASON_CRASH_NATIVE: return "native crash";
            case ApplicationExitInfo.REASON_ANR: return "not responding";
            case ApplicationExitInfo.REASON_USER_REQUESTED: return "closed by user";
            case ApplicationExitInfo.REASON_USER_STOPPED: return "stopped by user";
            case ApplicationExitInfo.REASON_EXCESSIVE_RESOURCE_USAGE: return "excessive resource use";
            default: return "other";
        }
    }

    // This app's own lines of the system log (an app reads only its own): SDL, Vulkan driver and system messages.
    private static String logcat() {
        try {
            final java.lang.Process p = new ProcessBuilder("logcat", "-d", "-v", "threadtime", "-t", "4000")
                .redirectErrorStream(true).start();
            final java.io.ByteArrayOutputStream bytes = new java.io.ByteArrayOutputStream();
            try (InputStream in = p.getInputStream()) {
                final byte[] buffer = new byte[65536];
                for (int n; (n = in.read(buffer)) > 0;)
                    bytes.write(buffer, 0, n);
            }
            return bytes.toString("UTF-8");
        } catch (IOException e) {
            return "(logcat failed: " + e + ")\n";
        }
    }

    private static void share(Activity activity, File zip) {
        final Uri uri = ReportProvider.uriFor(activity, zip);
        final Intent send = new Intent(Intent.ACTION_SEND);
        send.setType("application/zip");
        send.putExtra(Intent.EXTRA_STREAM, uri);
        send.putExtra(Intent.EXTRA_SUBJECT, "God Hand: Rearmed bug report " + zip.getName());
        send.setClipData(ClipData.newRawUri(zip.getName(), uri));
        send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        activity.startActivity(Intent.createChooser(send, "Send the bug report (" + (zip.length() >> 10) + " KB)"));
    }

    private static void line(StringBuilder s, String name, String value) {
        s.append(name).append(": ").append(value).append('\n');
    }

    private static void text(ZipOutputStream out, String name, String text) throws IOException {
        out.putNextEntry(new ZipEntry(name));
        out.write(text.getBytes(StandardCharsets.UTF_8));
        out.closeEntry();
    }

    private static void file(ZipOutputStream out, File file, String name) throws IOException {
        if (!file.isFile())
            return;
        try (InputStream in = new FileInputStream(file)) {
            copy(out, in, name);
        }
    }

    private static void copy(ZipOutputStream out, InputStream in, String name) throws IOException {
        out.putNextEntry(new ZipEntry(name));
        final byte[] buffer = new byte[65536];
        for (int n; (n = in.read(buffer)) > 0;)
            out.write(buffer, 0, n);
        out.closeEntry();
    }
}
