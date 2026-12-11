package io.github.god_hand_rearmed.ghr;

import android.app.AlertDialog;
import android.content.ComponentName;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Process;
import android.system.ErrnoException;
import android.system.Os;
import android.util.TypedValue;
import android.view.Gravity;
import android.widget.RelativeLayout;
import android.widget.TextView;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.IOException;
import java.util.Locale;

// The APK's only activity: SDL3's (libSDL3.so and SDL's own Java, packed by tools/android/build_apk.py) owns the window,
// its comings and goings, the touch screen, the keys and the controllers. The game is libGHR.so, entered at GHR_main
// (src/kamite/android_platform.cpp) on SDL's thread. SetupActivity, the launcher's, runs first.
public class GHRActivity extends SDLActivity {
    @Override
    protected void onCreate(Bundle state) {
        // The play folder SetupActivity settled on, for android_platform::prepare (before SDL starts the game's thread).
        try {
            Os.setenv("KAMITE_HOME", SetupActivity.home(this).getPath(), true);
        } catch (ErrnoException e) {
            // prepare() falls back to the app's own folder
        }
        super.onCreate(state);
        BugReport.catchCrashes(this);
        addReportButton();
    }

    // REPORT, small at the top's middle over the game (testers' builds): BugReport's note, zip and share sheet.
    private void addReportButton() {
        if (mLayout == null)
            return;
        final float dp = getResources().getDisplayMetrics().density;
        final TextView button = new TextView(this);
        button.setText("REPORT BUG");
        button.setTextColor(Color.argb(220, 255, 255, 255));
        button.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        button.setGravity(Gravity.CENTER);
        button.setPadding((int) (12 * dp), (int) (4 * dp), (int) (12 * dp), (int) (4 * dp));
        final GradientDrawable pill = new GradientDrawable();
        pill.setColor(Color.argb(110, 0, 0, 0));
        pill.setStroke((int) Math.max(1, dp), Color.argb(140, 255, 255, 255));
        pill.setCornerRadius(12 * dp);
        button.setBackground(pill);
        button.setOnClickListener(v -> BugReport.ask(this, mSurface));
        final RelativeLayout.LayoutParams params = new RelativeLayout.LayoutParams(
            RelativeLayout.LayoutParams.WRAP_CONTENT, RelativeLayout.LayoutParams.WRAP_CONTENT);
        params.addRule(RelativeLayout.ALIGN_PARENT_TOP);
        params.addRule(RelativeLayout.CENTER_HORIZONTAL);
        params.topMargin = (int) (6 * dp);
        mLayout.addView(button, params);
    }

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "GHR"};
    }

    @Override
    protected String getMainFunction() {
        return "GHR_main";
    }

    private static final int PICK_DRIVER = 0x47445256; // apart from SDL's file dialog's request codes

    // GRAPHICS > SELECT DRIVER FILE (android_platform::pickGpuDriver, from the game's thread): the file picker for a
    // driver zip, copied into <play folder>/drivers, where the newest zip is the one the next start loads.
    public void pickGpuDriver() {
        runOnUiThread(() -> {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            intent.setType("*/*"); // a zip comes as application/zip, x-zip-compressed or octet-stream
            startActivityForResult(intent, PICK_DRIVER);
        });
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request != PICK_DRIVER) {
            super.onActivityResult(request, result, data); // SDL's file dialog
            return;
        }
        if (result != RESULT_OK || data == null || data.getData() == null)
            return;
        final Uri uri = data.getData();
        final String name = SetupActivity.displayName(this, uri, "driver.zip");
        if (!name.toLowerCase(Locale.ROOT).endsWith(".zip")) {
            tell("“" + name + "” is not a zip: pick the driver's .zip (Turnip | malisx2).");
            return;
        }
        final File target = new File(new File(SetupActivity.home(this), "drivers"), name);
        new Thread(() -> {
            String error = null;
            try {
                SetupActivity.copy(this, uri, target, null);
                target.setLastModified(System.currentTimeMillis()); // the newest, even over a zip copied in just before
            } catch (IOException e) {
                error = e.getMessage();
            }
            final String failed = error;
            runOnUiThread(() -> {
                if (failed != null) {
                    tell("The driver could not be copied: " + failed);
                    return;
                }
                new AlertDialog.Builder(this)
                    .setTitle("GPU driver")
                    .setMessage(name + " is ready. Restart the game to use it?\nProgress since your last save is lost.")
                    .setPositiveButton("OK", (dialog, which) -> restart())
                    .setNegativeButton("Later", null)
                    .show();
            });
        }).start();
    }

    private void tell(String text) {
        new AlertDialog.Builder(this).setTitle("GPU driver").setMessage(text).setPositiveButton("OK", null).show();
    }

    // A new start of the app (SetupActivity, then the game in a fresh process): the driver is loaded only at a start.
    // Settings are saved as they change, so only unsaved game progress goes with the old process.
    private void restart() {
        startActivity(Intent.makeRestartActivityTask(new ComponentName(this, SetupActivity.class)));
        Process.killProcess(Process.myPid());
    }
}
