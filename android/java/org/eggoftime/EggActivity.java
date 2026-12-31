package org.eggoftime;

import android.Manifest;
import android.app.Activity;
import android.app.Presentation;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.hardware.display.DisplayManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.provider.Settings;
import android.view.Display;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import org.libsdl.app.SDL;
import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLControllerManager;

/* SDL's activity: loads libSDL3.so and libmain.so (the runtime), whose main() runs the game. The runtime loads
 * libeggoftime_game.so (the game library) itself. The static methods are the runtime's (runtime/android_files.c,
 * through JNI): the shared EggOfTime folder and the access to it. */
public class EggActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "main"};
    }

    /* A second display (a dual-screen device's second screen; also Developer options' simulated displays): the DS
     * bottom screen goes there, drawn by the runtime (runtime/second_display.c) on this Presentation's surface.
     * A TV (System Settings > Second display: Game, or Auto and a wired or wireless external display) gets the game
     * instead, as the PC shows it: SDL's layout moves onto the Presentation, and the phone shows the bottom screen
     * with the virtual pad over it, drawn by the runtime as the second display's picture. */
    private DisplayManager displays;
    private DisplayManager.DisplayListener displayListener;
    private Presentation presentation;
    private boolean tv;           /* the Presentation holds SDL's layout */
    private SurfaceView phoneView; /* the phone's view meanwhile */
    private static volatile int secondMode; /* the setting: 0 Auto, 1 Bottom screen, 2 Game (TV), 3 Top screen */

    static native void nativeSecondSurface(android.view.Surface surface);
    static native void nativeSecondTouch(boolean down, float x, float y);
    static native void nativeTvMode(boolean on);
    /* Every finger on the phone in TV mode: action 0 down, 1 move, 2 up; x, y in the view's pixels, w x h its size. */
    static native void nativePhoneTouch(int action, int id, float x, float y, float w, float h);

    private static void passSurface(android.view.Surface surface) {
        try {
            nativeSecondSurface(surface);
        } catch (UnsatisfiedLinkError e) { /* the runtime did not load: SDL shows its own error */
        }
    }

    private static void passTv(boolean on) {
        try {
            nativeTvMode(on);
        } catch (UnsatisfiedLinkError e) {
        }
    }

    /* The runtime: the Second display setting (at start and when it changes). */
    public static void setSecondMode(int mode) {
        secondMode = mode;
        final Activity a = SDL.getContext();
        if (a instanceof EggActivity) a.runOnUiThread(() -> ((EggActivity) a).followDisplays());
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
        dropPresentation();
        super.onDestroy();
    }

    /* The status and navigation bars hidden, until swiped in. SDL hides them once, as the game's window goes full
     * screen, and again when told they came back; a dual-screen handheld (AYN Thor) showed the gesture bar over the game
     * all the same (issue #110). Shown, then hidden: asking again for what was already asked is dropped before it
     * reaches the system. The second display's stay: that window is never the focused one, which is the one heeded. */
    private final Runnable hideBars = () -> {
        View decor = getWindow().getDecorView();
        if (Build.VERSION.SDK_INT >= 30) {
            WindowInsetsController c = decor.getWindowInsetsController();
            if (c == null) return;
            c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            c.show(WindowInsets.Type.systemBars());
            c.hide(WindowInsets.Type.systemBars());
            return;
        }
        decor.setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
            | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    };

    /* Now, and once the windows (the Presentation's too) have settled. */
    private void keepBarsHidden() {
        View decor = getWindow().getDecorView();
        decor.removeCallbacks(hideBars);
        hideBars.run();
        decor.postDelayed(hideBars, 1000);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) keepBarsHidden();
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK && !mBrokenLibraries && backBesideSelect(event)) {
            if (event.getAction() == KeyEvent.ACTION_DOWN) onNativeKeyDown(KeyEvent.KEYCODE_BACK);
            else if (event.getAction() == KeyEvent.ACTION_UP) onNativeKeyUp(KeyEvent.KEYCODE_BACK);
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    /* A gamepad's Back (a handheld's own) is SELECT to SDL. With a SELECT of its own too, Back goes in as the key, as
     * the navigation bar's does (runtime/controls.c maps it); on a pad without one, Back is its SELECT. */
    private static boolean backBesideSelect(KeyEvent event) {
        InputDevice device = event.getDevice();
        return device != null && SDLControllerManager.isDeviceSDLJoystick(event.getDeviceId())
                && device.hasKeys(KeyEvent.KEYCODE_BUTTON_SELECT)[0];
    }

    /* A display plugged in (HDMI, USB-C) or cast to (Wi-Fi): Display.getType, hidden from apps (TYPE_EXTERNAL 2,
     * TYPE_WIFI 3; a dual-screen handheld's second screen is built in, a simulated one an overlay). Not known: no. */
    private static boolean external(Display d) {
        try {
            int t = (Integer) Display.class.getMethod("getType").invoke(d);
            return t == 2 || t == 3;
        } catch (Exception e) {
            return false;
        }
    }

    /* The Presentation gone; SDL's layout back in the activity if it was on the TV. */
    private void dropPresentation() {
        Presentation p = presentation;
        presentation = null;
        if (p == null) return;
        if (tv) {
            tv = false;
            android.view.ViewParent parent = mLayout != null ? mLayout.getParent() : null;
            if (parent instanceof android.view.ViewGroup) ((android.view.ViewGroup) parent).removeView(mLayout);
            p.dismiss();
            passTv(false);
            phoneView = null; /* its surface goes with the content: the runtime stops drawing there */
            if (mLayout != null) setContentView(mLayout);
            if (mSurface != null) mSurface.requestFocus();
        } else {
            p.dismiss(); /* its surface is destroyed: the runtime stops drawing there */
        }
    }

    /* The first presentation display other than the activity's own gets the Presentation (a dual-screen handheld
     * reports both its screens as presentation displays, the game's own among them); none, or another one, or the
     * other use of it: the old one goes. */
    private void followDisplays() {
        if (displays == null) return;
        int own = getWindowManager().getDefaultDisplay().getDisplayId();
        Display d = null;
        for (Display x : displays.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION))
            if (x.getDisplayId() != own) { d = x; break; }
        int mode = secondMode;
        /* Top screen (a dual-screen add-on above the device): SDL's layout there too, showing the top screen alone */
        boolean wantTv = d != null && (mode == 2 || mode == 3 || (mode == 0 && external(d)));
        if (presentation != null && (d == null || presentation.getDisplay().getDisplayId() != d.getDisplayId() || tv != wantTv))
            dropPresentation();
        if (d == null || presentation != null) return;
        Presentation p = new Presentation(this, d);
        p.setCancelable(false); /* Back on the second screen does not take it away */
        /* Never the focused window: keys (a gamepad's buttons) stay with the activity, where SDL reads them; touches
         * still reach it. */
        p.getWindow().addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
        p.setOnDismissListener(x -> { if (presentation == p) presentation = null; });
        if (wantTv && mLayout != null) {
            passTv(true); /* before SDL's surface moves: the runtime's touch-first parts stand down */
            android.view.ViewParent parent = mLayout.getParent();
            if (parent instanceof android.view.ViewGroup) ((android.view.ViewGroup) parent).removeView(mLayout);
            p.setContentView(mLayout);
            phoneView = phoneSurface();
            setContentView(phoneView);
            phoneView.requestFocus();
            tv = true;
        } else {
            p.setContentView(bottomSurface(p));
        }
        try {
            p.show();
            presentation = p;
            keepBarsHidden();
        } catch (WindowManager.InvalidDisplayException e) { /* gone meanwhile */
            if (tv) {
                presentation = p;
                dropPresentation();
            }
        }
    }

    /* The bottom screen's view on a second display: its first finger is the DS touch screen's. */
    private SurfaceView bottomSurface(Presentation p) {
        SurfaceView view = new SurfaceView(p.getContext());
        view.getHolder().addCallback(surfaceCallback());
        view.setOnTouchListener((v, e) -> {
            int a = e.getActionMasked();
            try {
                nativeSecondTouch(a != android.view.MotionEvent.ACTION_UP && a != android.view.MotionEvent.ACTION_CANCEL, e.getX(0), e.getY(0));
            } catch (UnsatisfiedLinkError err) {
            }
            return true;
        });
        return view;
    }

    /* The phone's view in TV mode: the bottom screen and the pad, every finger passed on; the focused view, so a
     * gamepad's keys and sticks reach SDL as they would through its own surface. */
    private SurfaceView phoneSurface() {
        SurfaceView view = new SurfaceView(this);
        view.getHolder().addCallback(surfaceCallback());
        view.setFocusable(true);
        view.setFocusableInTouchMode(true);
        view.setOnKeyListener((v, code, e) -> SDLActivity.handleKeyEvent(v, code, e, null));
        view.setOnGenericMotionListener(SDLActivity.getMotionListener());
        view.setOnTouchListener((v, e) -> {
            int a = e.getActionMasked(), i = e.getActionIndex();
            float w = v.getWidth(), h = v.getHeight();
            try {
                switch (a) {
                case android.view.MotionEvent.ACTION_DOWN:
                case android.view.MotionEvent.ACTION_POINTER_DOWN:
                    nativePhoneTouch(0, e.getPointerId(i), e.getX(i), e.getY(i), w, h);
                    break;
                case android.view.MotionEvent.ACTION_MOVE:
                    for (int k = 0; k < e.getPointerCount(); k++) nativePhoneTouch(1, e.getPointerId(k), e.getX(k), e.getY(k), w, h);
                    break;
                case android.view.MotionEvent.ACTION_UP:
                case android.view.MotionEvent.ACTION_POINTER_UP:
                    nativePhoneTouch(2, e.getPointerId(i), e.getX(i), e.getY(i), w, h);
                    break;
                case android.view.MotionEvent.ACTION_CANCEL:
                    for (int k = 0; k < e.getPointerCount(); k++) nativePhoneTouch(2, e.getPointerId(k), e.getX(k), e.getY(k), w, h);
                    break;
                }
            } catch (UnsatisfiedLinkError err) {
            }
            return true;
        });
        return view;
    }

    private static SurfaceHolder.Callback surfaceCallback() {
        return new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder h) { passSurface(h.getSurface()); }
            @Override public void surfaceChanged(SurfaceHolder h, int format, int w, int hgt) {}
            @Override public void surfaceDestroyed(SurfaceHolder h) { passSurface(null); }
        };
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

    /* The Steam copy's folder (System Settings > Connect Steam version), picked with the system's folder picker, which
     * SDL does not offer: its tree URI, "" when none was chosen, null until then. Read access is kept across starts. */
    private static final int PICK_FOLDER = 0x5EA; /* SDL numbers its own requests from 0 */
    private static volatile String pickedFolder;

    public static void pickFolder() {
        pickedFolder = null;
        final Activity a = SDL.getContext();
        if (a == null) {
            pickedFolder = "";
            return;
        }
        a.runOnUiThread(() -> {
            try {
                a.startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), PICK_FOLDER);
            } catch (ActivityNotFoundException e) { /* no picker (some TVs): the EggOfTime/steam folder remains */
                pickedFolder = "";
            }
        });
    }

    public static String pickedFolder() {
        return pickedFolder;
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK_FOLDER) return;
        Uri tree = result == RESULT_OK && data != null ? data.getData() : null;
        if (tree != null) {
            try {
                getContentResolver().takePersistableUriPermission(tree, Intent.FLAG_GRANT_READ_URI_PERMISSION);
            } catch (SecurityException e) { /* readable until the app closes */
            }
        }
        pickedFolder = tree != null ? tree.toString() : "";
    }

    /* The URI of the file called name directly in a picked folder; null if there is none, or no access any more. */
    public static String folderFile(String tree, String name) {
        Activity a = SDL.getContext();
        if (a == null) return null;
        try {
            Uri t = Uri.parse(tree);
            Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(t, DocumentsContract.getTreeDocumentId(t));
            String[] columns = {DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME};
            try (Cursor c = a.getContentResolver().query(children, columns, null, null, null)) {
                while (c != null && c.moveToNext())
                    if (name.equalsIgnoreCase(c.getString(1)))
                        return DocumentsContract.buildDocumentUriUsingTree(t, c.getString(0)).toString();
            }
        } catch (RuntimeException e) { /* the folder is gone, or its access */
        }
        return null;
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

    /* The highest refresh rate the phone's screen offers at its present size (a 120 Hz screen in its 60 Hz mode
     * included), 0 if unknown: the first start's Framerate (display.c). */
    public static float maxRefreshRate() {
        Activity a = SDL.getContext();
        Display d = a != null ? a.getWindowManager().getDefaultDisplay() : null;
        if (d == null) return 0;
        Display.Mode now = d.getMode();
        float best = d.getRefreshRate();
        for (Display.Mode m : d.getSupportedModes()) {
            if (m.getPhysicalWidth() == now.getPhysicalWidth() && m.getPhysicalHeight() == now.getPhysicalHeight())
                best = Math.max(best, m.getRefreshRate());
        }
        return best;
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
    /** A RetroAchievements server call (runtime/cheevos.c, on a thread of its own): GET, or POST of post. The answer's
     *  body, its HTTP status in status[0]; null when no answer came. */
    public static byte[] http(String url, byte[] post, String contentType, String userAgent, int timeoutMs, int[] status) {
        java.net.HttpURLConnection c = null;
        try {
            c = (java.net.HttpURLConnection) new java.net.URL(url).openConnection();
            c.setConnectTimeout(timeoutMs);
            c.setReadTimeout(timeoutMs);
            c.setInstanceFollowRedirects(true);
            c.setRequestProperty("User-Agent", userAgent);
            if (post != null) {
                c.setDoOutput(true);
                c.setRequestMethod("POST");
                if (contentType != null) c.setRequestProperty("Content-Type", contentType);
                c.setFixedLengthStreamingMode(post.length);
                try (java.io.OutputStream out = c.getOutputStream()) { out.write(post); }
            }
            status[0] = c.getResponseCode();
            java.io.InputStream in = status[0] >= 400 ? c.getErrorStream() : c.getInputStream();
            java.io.ByteArrayOutputStream body = new java.io.ByteArrayOutputStream();
            if (in != null) {
                try (java.io.InputStream i = in) {
                    byte[] buf = new byte[16384];
                    for (int n; (n = i.read(buf)) > 0; ) body.write(buf, 0, n);
                }
            }
            return body.toByteArray();
        } catch (Exception e) {
            return null;
        } finally {
            if (c != null) c.disconnect();
        }
    }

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
