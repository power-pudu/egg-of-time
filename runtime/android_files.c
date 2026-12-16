/* Android: the player's files (the ROM, saves, mods, settings, the log) in an EggOfTime folder at the top of the
 * phone's shared storage, which any file manager and a PC over USB reach; the app's own folder
 * (Android/data/org.eggoftime/files, "the hidden folder") is hidden from them from Android 11.
 *
 * The folder needs access: the storage permission up to Android 10, "All files access" (a switch in the system's
 * settings) from Android 11. With it, the data folder (rt_data_dir) is the shared folder from the first moment; the
 * first time, every file the hidden folder has and the shared one lacks is copied across, nothing overwritten: where
 * both have one (and they differ), the shared folder's is used, the hidden copy stays, and the log names it. Without
 * it, the game runs from the hidden folder; once the window exists a screen says why access is wanted and offers
 * "Allow" (the prompt or the settings switch; given, the data folder switches to the shared one, copying across),
 * "Not now" (asked next start) and "Don't ask again" (the flag file ask_storage.no in the hidden folder). Access
 * taken away after the copy: the game falls back to the hidden folder and says the shared one cannot be read.
 *
 * The game library and its build kit stay in internal storage (game_build.c): never copied, never shared. The
 * Java side is EggActivity's static methods (sharedFolder, storageAllowed, askStorage). */
#ifdef __ANDROID__
#include "android_files.h"

#include <jni.h>
#include <stdio.h>
#include <string.h>

#include "controls.h"
#include "display.h"
#include "game_build.h"
#include "rt.h"
#include "ui_text.h"

#define ASK_NO "ask_storage.no" /* in the hidden folder: "Don't ask again" */
#define COPIED "shared.copied"  /* in the hidden folder: its files were copied across (access given) */
#define PLAYED "played.hidden"  /* in the hidden folder: played there after access was taken away */

static char hidden[1024], shared[1024]; /* both with a trailing '/' */
static char pending[4096];              /* lines for the log, said before it was open */
static int log_open;
static int kept;                        /* files left in the hidden folder, the shared one having its own */
static int failed;                      /* files that could not be copied across (tried again next start) */
static int played_hidden;               /* PLAYED: where both differ, the newer copy wins */
static enum { NOTE_NONE, NOTE_HIDDEN, NOTE_MOVED, NOTE_LOST } note;

static void say(const char *fmt, const char *arg) {
    char line[1200];
    snprintf(line, sizeof line, fmt, arg);
    if (log_open) rt_log("%s", line);
    else if (strlen(pending) + strlen(line) + 2 < sizeof pending) strcat(pending, line), strcat(pending, "\n");
}

/* ---- Java ---- */

static jmethodID method(JNIEnv *env, jclass *cls, const char *name, const char *sig) {
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (!activity) return NULL;
    *cls = (*env)->GetObjectClass(env, activity);
    (*env)->DeleteLocalRef(env, activity);
    return *cls ? (*env)->GetStaticMethodID(env, *cls, name, sig) : NULL;
}

static int storage_allowed(void) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass cls = NULL;
    jmethodID m = env ? method(env, &cls, "storageAllowed", "()Z") : NULL;
    int ok = m && (*env)->CallStaticBooleanMethod(env, cls, m);
    if (env && (*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env), ok = 0;
    if (cls) (*env)->DeleteLocalRef(env, cls);
    return ok;
}

/* A static method's string, called with up to two strings, in out; 0 for null. */
static int java_string(char *out, size_t n, const char *name, const char *arg1, const char *arg2) {
    out[0] = 0;
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass cls = NULL;
    jmethodID m = env ? method(env, &cls, name, arg2 ? "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;"
                                                     : "()Ljava/lang/String;") : NULL;
    jstring a = m && arg2 ? (*env)->NewStringUTF(env, arg1) : NULL, b = m && arg2 ? (*env)->NewStringUTF(env, arg2) : NULL;
    jstring s = m ? (jstring)(*env)->CallStaticObjectMethod(env, cls, m, a, b) : NULL;
    if (env && (*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env), s = NULL;
    int ok = 0;
    if (s) {
        const char *c = (*env)->GetStringUTFChars(env, s, NULL);
        if (c) ok = snprintf(out, n, "%s", c) < (int)n, (*env)->ReleaseStringUTFChars(env, s, c);
        (*env)->DeleteLocalRef(env, s);
    }
    if (a) (*env)->DeleteLocalRef(env, a);
    if (b) (*env)->DeleteLocalRef(env, b);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    return ok;
}

static void shared_folder(char *out, size_t n) {
    if (java_string(out, n, "sharedFolder", NULL, NULL)) SDL_strlcat(out, "/", n);
}

static void ask_storage_settings(void) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass cls = NULL;
    jmethodID m = env ? method(env, &cls, "askStorage", "()V") : NULL;
    if (m) (*env)->CallStaticVoidMethod(env, cls, m);
    if (env && (*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
}

/* ---- copying across ---- */

static int exists(const char *path) { return SDL_GetPathInfo(path, NULL); }

/* The shared folder can be written (made if missing): access given is not always access the app has (Android 10 and
 * older mount the storage for the app by the permissions it had when it started). */
static int usable(void) {
    char probe[1100];
    snprintf(probe, sizeof probe, "%s.egg_probe", shared);
    SDL_CreateDirectory(shared);
    int ok = SDL_SaveFile(probe, "", 0);
    SDL_RemovePath(probe);
    return ok;
}

/* The two files hold the same bytes. */
static int same_file(const char *a, const char *b) {
    SDL_PathInfo ia, ib;
    if (!SDL_GetPathInfo(a, &ia) || !SDL_GetPathInfo(b, &ib) || ia.size != ib.size) return 0;
    SDL_IOStream *fa = SDL_IOFromFile(a, "rb"), *fb = SDL_IOFromFile(b, "rb");
    static char ba[1 << 16], bb[1 << 16];
    int same = fa && fb;
    while (same) {
        size_t na = SDL_ReadIO(fa, ba, sizeof ba), nb = SDL_ReadIO(fb, bb, sizeof bb);
        if (na != nb || memcmp(ba, bb, na)) same = 0;
        if (!na) break;
    }
    if (fa) SDL_CloseIO(fa);
    if (fb) SDL_CloseIO(fb);
    return same;
}

/* Copied through <to>.tmp and renamed, so a copy cut short is never taken for the file. */
static int copy_file(const char *from, const char *to) {
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", to);
    SDL_IOStream *in = SDL_IOFromFile(from, "rb"), *out = in ? SDL_IOFromFile(tmp, "wb") : NULL;
    static char buf[1 << 20];
    int ok = in && out;
    for (size_t n; ok && (n = SDL_ReadIO(in, buf, sizeof buf)) > 0;) ok = SDL_WriteIO(out, buf, n) == n;
    if (in) SDL_CloseIO(in);
    if (out && !SDL_CloseIO(out)) ok = 0;
    if (ok) ok = SDL_RenamePath(tmp, to);
    if (!ok) SDL_RemovePath(tmp);
    return ok;
}

static SDL_EnumerationResult SDLCALL copy_entry(void *userdata, const char *dirname, const char *fname) {
    const char *rel = userdata; /* the folder's path under the hidden folder ("" or "rom/") */
    if (!*rel && (!strcmp(fname, "game") || !strcmp(fname, "kit") || !strcmp(fname, "eggoftime.log") ||
                  !strcmp(fname, ASK_NO) || !strcmp(fname, COPIED) || !strcmp(fname, PLAYED)))
        return SDL_ENUM_CONTINUE; /* the game build's, the log, this file's flags: not the player's files */
    char from[1100], to[1100], sub[1024];
    snprintf(from, sizeof from, "%s%s", dirname, fname);
    snprintf(sub, sizeof sub, "%s%s", rel, fname);
    snprintf(to, sizeof to, "%s%s", shared, sub);
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(from, &info)) return SDL_ENUM_CONTINUE;
    if (info.type == SDL_PATHTYPE_DIRECTORY) {
        SDL_CreateDirectory(to);
        strcat(sub, "/");
        SDL_EnumerateDirectory(from, copy_entry, sub);
    } else if (!exists(to)) {
        if (!copy_file(from, to)) say("files: cannot copy %s to the EggOfTime folder", sub), failed++;
    } else if (!same_file(from, to)) {
        SDL_PathInfo there;
        if (played_hidden && SDL_GetPathInfo(to, &there) && info.modify_time > there.modify_time) {
            /* Played in the hidden folder while the shared one could not be read: its copy is the newer one. The
             * shared one is kept beside it (<name>.bak, or .bak2...), never deleted. */
            char bak[1200];
            snprintf(bak, sizeof bak, "%s.bak", to);
            for (int i = 2; exists(bak) && i < 100; i++) snprintf(bak, sizeof bak, "%s.bak%d", to, i);
            if (SDL_RenamePath(to, bak) && copy_file(from, to)) say("files: newer in the hidden folder, copied: %s", sub);
            else say("files: cannot copy %s to the EggOfTime folder", sub), failed++;
        } else {
            say("files: left in the hidden folder: %s", sub);
            kept++;
        }
    }
    return SDL_ENUM_CONTINUE;
}

/* The hidden folder's files copied across (the first time access is given), and the flag that says so; 0 if a
 * file could not be copied: the game then stays in the hidden folder this time (a save or the ROM left behind
 * would look lost), and tries again next start. */
static int copy_across(void) {
    char flag[1100], played[1100];
    snprintf(flag, sizeof flag, "%s" COPIED, hidden);
    snprintf(played, sizeof played, "%s" PLAYED, hidden);
    if (exists(flag)) return 1;
    played_hidden = exists(played);
    failed = kept = 0;
    SDL_EnumerateDirectory(hidden, copy_entry, "");
    if (failed) {
        say("files: not everything could be copied to %s: playing from the hidden folder", shared);
        return 0;
    }
    SDL_SaveFile(flag, "", 0);
    SDL_RemovePath(played);
    say("files: the hidden folder's files copied to %s", shared);
    note = NOTE_MOVED;
    return 1;
}

void android_files_find(char *data_dir, size_t n) {
    const char *ext = SDL_GetAndroidExternalStoragePath();
    snprintf(hidden, sizeof hidden, "%s/", ext ? ext : ".");
    shared_folder(shared, sizeof shared);
    char flag[1100];
    snprintf(flag, sizeof flag, "%s" COPIED, hidden);
    int allowed = shared[0] && storage_allowed();
    if (allowed && usable() && copy_across()) {
        snprintf(data_dir, n, "%s", shared);
        return;
    }
    snprintf(data_dir, n, "%s", hidden);
    if (!allowed && shared[0] && exists(flag)) { /* access given before, taken away since */
        char played[1100];
        snprintf(played, sizeof played, "%s" PLAYED, hidden);
        SDL_SaveFile(played, "", 0);
        SDL_RemovePath(flag);
        say("files: %s cannot be read: playing from the hidden folder", shared);
        note = NOTE_LOST;
    }
}

void android_files_log(void) {
    log_open = 1;
    for (char *line = pending, *end; *line; line = end + 1) {
        if (!(end = strchr(line, '\n'))) break;
        *end = 0;
        rt_log("%s", line);
    }
    pending[0] = 0;
}

/* ---- the screens ---- */

static uint32_t (*base_keys)(Uint64 now);
static SDL_AtomicInt answered; /* the permission prompt (up to Android 10) was answered */

static void SDLCALL prompt_answered(void *userdata, const char *permission, bool granted) {
    (void)userdata, (void)permission, (void)granted;
    SDL_SetAtomicInt(&answered, 1);
}

/* Reading asked first, then writing (the system gives only what is asked for, and both are needed). */
static void SDLCALL read_answered(void *userdata, const char *permission, bool granted) {
    (void)userdata, (void)permission;
    if (granted) SDL_RequestAndroidPermission("android.permission.WRITE_EXTERNAL_STORAGE", prompt_answered, NULL);
    else SDL_SetAtomicInt(&answered, 1);
}

/* The waiting screen's keys: its one choice taken once access is given (looked at every quarter second) or the
 * prompt was answered. */
static uint32_t waiting_keys(Uint64 now) {
    static Uint64 next;
    static int done;
    if (!done && now >= next) next = now + 250, done = SDL_GetAtomicInt(&answered) || storage_allowed();
    return (base_keys ? base_keys(now) : 0) | (done ? KEY_A : 0);
}

static int show_note(uint32_t (*extra_keys)(Uint64 now)) {
    static const char *const ok[] = {"OK"};
    const char *text[2] = {"Egg of Time", NULL};
    switch (note) {
    case NOTE_NONE: return 1;
    case NOTE_HIDDEN:
        text[1] = ui_text("Your files are in Android/data/org.eggoftime/files. File access can be allowed later in "
                          "Android's settings for Egg of Time.");
        break;
    case NOTE_MOVED:
        if (!kept) return 1;
        text[1] = ui_text("Your files are now in the EggOfTime folder. Files it already had were kept; the old copies "
                          "stay in Android/data/org.eggoftime/files (see eggoftime.log).");
        break;
    case NOTE_LOST:
        text[1] = ui_text("The EggOfTime folder cannot be read: allow file access again in Android's settings for "
                          "Egg of Time. Playing from Android/data/org.eggoftime/files.");
        break;
    }
    note = NOTE_NONE;
    return game_build_choose(text, 2, ok, 1, 0, extra_keys) >= 0;
}

int android_storage_screen(uint32_t (*extra_keys)(Uint64 now)) {
    char flag[1100];
    snprintf(flag, sizeof flag, "%s" ASK_NO, hidden);
    /* Not asked when access is given but the copy across failed (said in the log; tried again next start). */
    if (!strcmp(rt_data_dir(), hidden) && shared[0] && note != NOTE_LOST && !exists(flag) && !storage_allowed()) {
        const char *const text[] = {"Egg of Time",
                                    ui_text("Egg of Time keeps your ROM, saves and mods in an EggOfTime folder on your "
                                            "phone, where file managers and a PC can reach them. That needs access to "
                                            "your files.")};
        const char *const choices[] = {ui_text("Allow"), ui_text("Not now"), ui_text("Don't ask again")};
        int c = game_build_choose(text, 2, choices, 3, 1, extra_keys);
        if (c < 0) return 0;
        if (c == 0) {
            SDL_SetAtomicInt(&answered, 0);
            if (SDL_GetAndroidSDKVersion() >= 30) ask_storage_settings();
            else SDL_RequestAndroidPermission("android.permission.READ_EXTERNAL_STORAGE", read_answered, NULL);
            const char *const wait[] = {"Egg of Time", ui_text("Turn on file access for Egg of Time, then come back here.")};
            const char *const cont[] = {ui_text("Continue")};
            base_keys = extra_keys;
            if (game_build_choose(wait, 2, cont, 1, 0, waiting_keys) < 0) return 0;
        }
        if (c == 0 && storage_allowed() && usable() && copy_across()) {
            rt_set_data_dir(shared);
            display_reload_settings(); /* the shared folder's settings, where it had its own */
            controls_init();
        } else {
            if (c == 2) SDL_SaveFile(flag, "", 0);
            rt_log("files: access to %s %s; the data folder stays %s", shared,
                   c == 2 ? "refused for good" : "not given", hidden);
            note = NOTE_HIDDEN;
        }
    }
    return show_note(extra_keys);
}

int android_view_rom(char *out, size_t n) {
    return java_string(out, n, "viewRom", NULL, NULL);
}

void android_pick_folder(void) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass cls = NULL;
    jmethodID m = env ? method(env, &cls, "pickFolder", "()V") : NULL;
    if (m) (*env)->CallStaticVoidMethod(env, cls, m);
    if (env && (*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
}

int android_picked_folder(char *uri, size_t n) { return java_string(uri, n, "pickedFolder", NULL, NULL); }

int android_folder_file(const char *uri, const char *name, char *out, size_t n) {
    return java_string(out, n, "folderFile", uri, name);
}

void android_set_portrait(int on) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass cls = NULL;
    jmethodID m = env ? method(env, &cls, "setPortrait", "(Z)V") : NULL;
    if (m) (*env)->CallStaticVoidMethod(env, cls, m, (jboolean)(on != 0));
    if (env && (*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
}

void android_set_second_mode(int mode) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass cls = NULL;
    jmethodID m = env ? method(env, &cls, "setSecondMode", "(I)V") : NULL;
    if (m) (*env)->CallStaticVoidMethod(env, cls, m, (jint)mode);
    if (env && (*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
}

int android_max_refresh(void) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass cls = NULL;
    jmethodID m = env ? method(env, &cls, "maxRefreshRate", "()F") : NULL;
    float hz = m ? (*env)->CallStaticFloatMethod(env, cls, m) : 0;
    if (env && (*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env), hz = 0;
    if (cls) (*env)->DeleteLocalRef(env, cls);
    return (int)(hz + 0.5f);
}
#else
int android_max_refresh(void) { return 0; }
void android_set_portrait(int on) { (void)on; }
void android_set_second_mode(int mode) { (void)mode; }
#endif
