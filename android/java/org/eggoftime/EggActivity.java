package org.eggoftime;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.Settings;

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
