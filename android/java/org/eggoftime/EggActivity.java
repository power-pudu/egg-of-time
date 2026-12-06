package org.eggoftime;

import android.Manifest;
import android.app.Activity;
import android.app.Presentation;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageManager;
import android.hardware.display.DisplayManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.view.Display;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.WindowManager;

import org.libsdl.app.SDL;
import org.libsdl.app.SDLActivity;

/* SDL's activity: loads libSDL3.so and libmain.so (the runtime), whose main() runs the game. The runtime loads
 * libeggoftime_game.so (the game library) itself. The static methods are the runtime's (runtime/android_files.c,
 * through JNI): the shared EggOfTime folder and the access to it. */
public class EggActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "main"};
    }

    /* A second display (a dual-screen device's second screen; also Developer options' simulated displays): the DS
     * bottom screen goes there, drawn by the runtime (runtime/second_display.c) on this Presentation's surface. */
    private DisplayManager displays;
    private DisplayManager.DisplayListener displayListener;
    private Presentation presentation;

    static native void nativeSecondSurface(android.view.Surface surface);
    static native void nativeSecondTouch(boolean down, float x, float y);

    private static void passSurface(android.view.Surface surface) {
        try {
            nativeSecondSurface(surface);
        } catch (UnsatisfiedLinkError e) { /* the runtime did not load: SDL shows its own error */
        }
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        displays = (DisplayManager) getSystemService(DISPLAY_SERVICE);
        if (displays == null) return;
        displayListener = new DisplayManager.DisplayListener() {
            @Override public void onDisplayAdded(int id) { followDisplays(); }
            @Override public void onDisplayRemoved(int id) { followDisplays(); }
            @Override public void onDisplayChanged(int id) { followDisplays(); }
        };
        displays.registerDisplayListener(displayListener, null);
        followDisplays();
    }

    @Override
    protected void onDestroy() {
        if (displays != null && displayListener != null) displays.unregisterDisplayListener(displayListener);
        if (presentation != null) presentation.dismiss();
        presentation = null;
        super.onDestroy();
    }

    /* The first presentation display other than the activity's own gets the Presentation (a dual-screen handheld
     * reports both its screens as presentation displays, the game's own among them); none, or another one: the old
     * one goes. */
    private void followDisplays() {
        int own = getWindowManager().getDefaultDisplay().getDisplayId();
        Display d = null;
        for (Display x : displays.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION))
            if (x.getDisplayId() != own) { d = x; break; }
        if (presentation != null && (d == null || presentation.getDisplay().getDisplayId() != d.getDisplayId())) {
            presentation.dismiss(); /* its surface is destroyed: the runtime stops drawing there */
            presentation = null;
        }
        if (d == null || presentation != null) return;
        Presentation p = new Presentation(this, d);
        p.setCancelable(false); /* Back on the second screen does not take the bottom screen away */
        /* Never the focused window: keys (a gamepad's buttons) stay with the activity, where SDL reads them; touches
         * still reach it. */
        p.getWindow().addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
        p.setOnDismissListener(x -> { if (presentation == p) presentation = null; });
        SurfaceView view = new SurfaceView(p.getContext());
        view.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder h) { passSurface(h.getSurface()); }
            @Override public void surfaceChanged(SurfaceHolder h, int format, int w, int hgt) {}
            @Override public void surfaceDestroyed(SurfaceHolder h) { passSurface(null); }
        });
        view.setOnTouchListener((v, e) -> { /* the first finger: the DS touch screen's */
            int a = e.getActionMasked();
            try {
                nativeSecondTouch(a != android.view.MotionEvent.ACTION_UP && a != android.view.MotionEvent.ACTION_CANCEL, e.getX(0), e.getY(0));
            } catch (UnsatisfiedLinkError err) {
            }
            return true;
        });
        p.setContentView(view);
        try {
            p.show();
            presentation = p;
        } catch (WindowManager.InvalidDisplayException e) { /* gone meanwhile */
        }
    }

    /* The ROM the app was opened with (ACTION_VIEW: a frontend's launch), as SDL opens it: a content:// URI as it is,
     * a file:// one as its path; null if it was not. */
    public static String viewRom() {
        Activity a = SDL.getContext();
        Intent i = a != null ? a.getIntent() : null;
        Uri u = i != null && Intent.ACTION_VIEW.equals(i.getAction()) ? i.getData() : null;
        if (u == null) return null;
        return "file".equals(u.getScheme()) ? u.getPath() : u.toString();
    }

    /* The player's folder at the top of the shared storage. */
    public static String sharedFolder() {
        return Environment.getExternalStorageDirectory().getAbsolutePath() + "/EggOfTime";
    }

    /* The app may read and write the shared folder: "All files access" from Android 11, else the storage permissions
     * (reading and writing: the prompt gives both; with writing alone the storage is not mounted for the app). */
    public static boolean storageAllowed() {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        Activity a = SDL.getContext();
        return a != null && a.checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED
            && a.checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    /* The Portrait layout: the activity upright, else landscape (either way up, the manifest's sensorLandscape). */
    public static void setPortrait(boolean portrait) {
        final Activity a = SDL.getContext();
        if (a == null) return;
        final int o = portrait ? ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT : ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE;
        a.runOnUiThread(() -> a.setRequestedOrientation(o));
    }

    /* Android 11 and later: opens the system's "All files access" switch for this app (the app goes to the background
     * meanwhile). Earlier versions ask with the permission prompt (SDL_RequestAndroidPermission). */
    public static void askStorage() {
        Activity a = SDL.getContext();
        if (a == null || Build.VERSION.SDK_INT < 30) return;
        Intent i = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + a.getPackageName()));
        try {
            a.startActivity(i);
        } catch (Exception e) { /* no such page on this phone: the list of every app's access */
            a.startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
        }
    }
}
