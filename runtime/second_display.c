/* The second display: see second_display.h. Java (EggActivity) finds a presentation display, shows a Presentation with a
 * SurfaceView there and passes its surface here (nativeSecondSurface; null when it goes). A thread then owns an EGL
 * context on that surface (OpenGL ES 2) and draws each new picture the display thread submits, fitted to the display
 * with black bars. SDL's context stays the display thread's; this one is only ever current on its own thread. */
#include "second_display.h"
#include "cores.h"

#include <SDL3/SDL.h>

#include "screen_fit.h"

int sd_map_touch(SDL_FRect pic, float x, float y, int *px, int *py) { return fit_point(pic, 256, 192, x, y, px, py); }

/* ---- the hand-off: two frames, the writer's and the drawer's, swapped under the lock ---- */
static SDL_Mutex *lock;
static SDL_Condition *wake;
static SdFrame frames[2];
static int writer_at, fresh, open_;

int sd_open(void) {
    if (!lock) lock = SDL_CreateMutex(), wake = SDL_CreateCondition();
    if (!lock || !wake) return 0;
    SDL_LockMutex(lock);
    open_ = 1, fresh = 0;
    SDL_UnlockMutex(lock);
    return 1;
}

/* *buf with room for n pixels (grown when short); 0 if it cannot be. */
static int room(uint32_t **buf, size_t *have, size_t n) {
    if (*have >= n) return 1;
    SDL_free(*buf);
    *buf = SDL_malloc(n * 4);
    *have = *buf ? n : 0;
    return *buf != NULL;
}

void sd_put(const uint32_t *px, int w, int h, int enlarge, const uint32_t *hd, int k, SDL_Rect hd_rect, int lcd) {
    if (!lock) return;
    SDL_LockMutex(lock); /* held while copying: the drawer only swaps under it, it never draws under it */
    SdFrame *f = &frames[writer_at];
    size_t hd_n = hd ? (size_t)hd_rect.w * k * hd_rect.h * k : 0;
    if (open_ && room(&f->pic, &f->pic_have, (size_t)w * h)) {
        SDL_memcpy(f->pic, px, (size_t)w * h * 4);
        f->k = hd && room(&f->hd, &f->hd_have, hd_n) ? k : 0;
        if (f->k) SDL_memcpy(f->hd, hd, hd_n * 4), f->hd_rect = hd_rect;
        f->w = w, f->h = h, f->enlarge = enlarge, f->lcd = lcd, f->has_pic = 1;
        fresh = 1;
        SDL_SignalCondition(wake);
    }
    SDL_UnlockMutex(lock);
}

void sd_poke(void) {
    if (!lock) return;
    SDL_LockMutex(lock);
    if (open_) fresh = 1, SDL_SignalCondition(wake);
    SDL_UnlockMutex(lock);
}

const SdFrame *sd_take(void) {
    if (!lock) return NULL;
    SDL_LockMutex(lock);
    while (open_ && !fresh) SDL_WaitCondition(wake, lock);
    const SdFrame *f = NULL;
    if (open_) {
        f = &frames[writer_at];
        writer_at ^= 1, fresh = 0; /* the writer goes on in the other frame */
        frames[writer_at].has_pic = 0;
    }
    SDL_UnlockMutex(lock);
    return f;
}

void sd_close(void) {
    if (!lock) return;
    SDL_LockMutex(lock);
    open_ = 0;
    SDL_SignalCondition(wake);
    SDL_UnlockMutex(lock);
}

void sd_free(void) {
    if (!lock) return;
    SDL_LockMutex(lock);
    for (int i = 0; i < 2; i++) {
        SDL_free(frames[i].pic), SDL_free(frames[i].hd);
        frames[i] = (SdFrame){0};
    }
    fresh = 0;
    SDL_UnlockMutex(lock);
}

#ifdef __ANDROID__
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include "rt.h"

static SDL_AtomicInt on;
static SDL_Thread *thread;
static ANativeWindow *window;
static SDL_Mutex *drawn_lock;
static SDL_FRect drawn_at;            /* where the picture was last drawn (surface pixels from the top left; drawn_lock) */
static SDL_AtomicInt touch_down, touch_at; /* the finger: down on the picture, and its point (x | y << 16) */
static SDL_AtomicInt tv, tv_bottom, surf_w, surf_h; /* TV mode, and the bottom screen shown meanwhile; the surface's size as last drawn */
/* The overlay (TV mode: the pad), under drawn_lock: its pixels and a count of its changes. */
static uint32_t *ov_px;
static int ov_w, ov_h, ov_serial;

int second_display_moved(void) { return SDL_GetAtomicInt(&tv); }
int second_display_tv(void) { return SDL_GetAtomicInt(&tv) && !SDL_GetAtomicInt(&tv_bottom); }

void second_display_tv_bottom(int show) {
    if (SDL_GetAtomicInt(&tv_bottom) != show) SDL_SetAtomicInt(&tv_bottom, show), sd_poke();
}

void second_display_size(int *w, int *h) { *w = SDL_GetAtomicInt(&surf_w), *h = SDL_GetAtomicInt(&surf_h); }

SDL_FRect second_display_picture(void) {
    SDL_FRect r = {0, 0, 0, 0};
    if (!drawn_lock) return r;
    SDL_LockMutex(drawn_lock);
    r = drawn_at;
    SDL_UnlockMutex(drawn_lock);
    return r;
}

void second_display_overlay(const uint32_t *px, int w, int h) {
    if (!SDL_GetAtomicInt(&on) || !drawn_lock) return;
    SDL_LockMutex(drawn_lock);
    if (!px) {
        ov_w = ov_h = 0;
    } else if ((size_t)w * h <= (size_t)ov_w * ov_h || (SDL_free(ov_px), ov_px = SDL_malloc((size_t)w * h * 4))) {
        SDL_memcpy(ov_px, px, (size_t)w * h * 4), ov_w = w, ov_h = h;
    } else {
        ov_w = ov_h = 0;
    }
    ov_serial++;
    SDL_UnlockMutex(drawn_lock);
    sd_poke();
}

/* The finger on the bottom screen (TV mode): the first the pad has not taken, while it stays down. */
static SDL_FingerID touch_finger;

void second_display_finger(const SDL_Event *e, int pad_owned) {
    SDL_FingerID id = e->tfinger.fingerID;
    if (e->type == SDL_EVENT_FINGER_UP || e->type == SDL_EVENT_FINGER_CANCELED) {
        if (id == touch_finger) touch_finger = 0, SDL_SetAtomicInt(&touch_down, 0);
        return;
    }
    if (e->type == SDL_EVENT_FINGER_DOWN && !touch_finger && !pad_owned) touch_finger = id;
    if (id != touch_finger || !drawn_lock) return;
    int px = 0, py = 0, in;
    SDL_LockMutex(drawn_lock);
    in = sd_map_touch(drawn_at, e->tfinger.x * (float)SDL_GetAtomicInt(&surf_w), e->tfinger.y * (float)SDL_GetAtomicInt(&surf_h), &px, &py);
    SDL_UnlockMutex(drawn_lock);
    if (in) SDL_SetAtomicInt(&touch_at, px | py << 16);
    SDL_SetAtomicInt(&touch_down, in);
}

int second_display_touch(int *x, int *y) {
    if (!SDL_GetAtomicInt(&on) || !SDL_GetAtomicInt(&touch_down)) return 0;
    int at = SDL_GetAtomicInt(&touch_at);
    *x = at & 0xFFFF, *y = at >> 16;
    return 1;
}

int second_display_on(void) { return SDL_GetAtomicInt(&on) && !SDL_GetAtomicInt(&tv); }

void second_display_submit(const uint32_t *px, int w, int h, int enlarge, const uint32_t *hd, int k, SDL_Rect hd_rect, int lcd) {
    if (SDL_GetAtomicInt(&on)) sd_put(px, w, h, enlarge, hd, k, hd_rect, lcd);
}

static GLuint shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    return s;
}

static int draw_thread(void *unused) {
    cores_take(CORES_OTHER);
    (void)unused;
    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLConfig cfg;
    EGLint n = 0;
    static const EGLint want[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RED_SIZE, 8,
                                  EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
    static const EGLint ctx_attr[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    EGLSurface surf = EGL_NO_SURFACE;
    EGLContext ctx = EGL_NO_CONTEXT;
    if (!eglInitialize(dpy, NULL, NULL) || !eglChooseConfig(dpy, want, &cfg, 1, &n) || n < 1 ||
        (surf = eglCreateWindowSurface(dpy, cfg, window, NULL)) == EGL_NO_SURFACE ||
        (ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attr)) == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, surf, surf, ctx)) {
        rt_log("second display: EGL failed (0x%x)", eglGetError());
        SDL_SetAtomicInt(&on, 0); /* the main window shows the layout again (on was set before this thread started) */
        goto done;
    }
    /* Coordinates finer than a pixel of a 256 wide picture do not fit mediump's 16 bits. */
#define HIGHP "\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
    static const char *vs = "attribute vec2 p; varying vec2 t;"
                            "void main() { t = vec2(p.x, -p.y) * 0.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); }";
    /* LCD: the DS pixel grid (as display.c's lcd_grid): per screen pixel, a scanline factor times a subpixel stripe
     * factor per channel; multiplied into what is drawn. t: the place in the 256 x 192 picture. */
    static const char *lcd_fs = HIGHP "varying vec2 t;"
                                "void main() { vec2 f = fract(t * vec2(256.0, 192.0)) * 6.2831853;"
                                "float row = (16.0 + sin(f.y)) / 17.0;"
                                "vec3 ph = vec3(1.5707963, 1.5707963 - 2.0943951, 1.5707963 - 4.1887902);"
                                "gl_FragColor = vec4(row * (4.0 + sin(f.x + ph)) / 5.0, 1.0); }";
    /* The picture as the main window's internal resolution shows it: enlarged n times with hard pixels, then smoothed to
     * the size it is shown at. i, f: the enlarged picture's pixel left of the point and how far on to the next; each
     * one's pixel in the picture, and the texture's own smoothing between the two. */
    static const char *sharp_fs = HIGHP "varying vec2 t; uniform sampler2D s; uniform vec2 size; uniform float n;"
                                  "void main() { vec2 p = t * size * n - 0.5, i = floor(p), f = p - i;"
                                  "vec2 a = floor((i + 0.5) / n), b = floor((i + 1.5) / n);"
                                  "gl_FragColor = texture2D(s, (mix(a, b, f) + 0.5) / size); }";
    GLuint prog = glCreateProgram(), grid = glCreateProgram(), sharp = glCreateProgram();
    glAttachShader(prog, shader(GL_VERTEX_SHADER, vs));
    glAttachShader(prog, shader(GL_FRAGMENT_SHADER, "precision mediump float; varying vec2 t; uniform sampler2D s;"
                                                    "void main() { gl_FragColor = texture2D(s, t); }"));
    glAttachShader(grid, shader(GL_VERTEX_SHADER, vs));
    glAttachShader(grid, shader(GL_FRAGMENT_SHADER, lcd_fs));
    glAttachShader(sharp, shader(GL_VERTEX_SHADER, vs));
    glAttachShader(sharp, shader(GL_FRAGMENT_SHADER, sharp_fs));
    glBindAttribLocation(sharp, 0, "p");
    glBindAttribLocation(prog, 0, "p");
    glBindAttribLocation(grid, 0, "p");
    glLinkProgram(prog);
    glLinkProgram(grid);
    glLinkProgram(sharp);
    GLint at_size = glGetUniformLocation(sharp, "size"), at_n = glGetUniformLocation(sharp, "n");
    static const GLfloat quad[] = {-1, -1, 1, -1, -1, 1, 1, 1};
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, quad);
    glEnableVertexAttribArray(0);
    GLuint tex[3]; /* the picture, its HD layer, the overlay */
    glGenTextures(3, tex);
    for (int i = 0; i < 3; i++) {
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); /* the HD layer: smooth, as the main window's */
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
    rt_log("second display: drawing on %d x %d", ANativeWindow_getWidth(window), ANativeWindow_getHeight(window));
    SDL_SetAtomicInt(&surf_w, ANativeWindow_getWidth(window)), SDL_SetAtomicInt(&surf_h, ANativeWindow_getHeight(window)); /* the pad's canvas */
    const SdFrame *f;
    int filter = GL_NEAREST, enlarge = 0, pic_w = 0, pic_h = 0, k = 0, lcd = 0, have_pic = 0, ov_seen = -1, ov_on = 0;
    SDL_Rect part = {0, 0, 0, 0};
    uint32_t *ov_copy = NULL;
    size_t ov_have = 0;
    while ((f = sd_take())) { /* this thread's frame until the next take: uploaded without the lock */
        if (f->has_pic) {
            enlarge = f->enlarge, pic_w = f->w, pic_h = f->h;
            filter = enlarge ? GL_LINEAR : GL_NEAREST, k = f->k, lcd = f->lcd, part = f->hd_rect, have_pic = 1;
            glBindTexture(GL_TEXTURE_2D, tex[0]); /* ABGR words: R, G, B, A bytes */
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, f->w, f->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, f->pic);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
            if (k) glBindTexture(GL_TEXTURE_2D, tex[1]), glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, part.w * k, part.h * k, 0, GL_RGBA, GL_UNSIGNED_BYTE, f->hd);
        }
        int ow = 0, oh = 0, ov_new = 0; /* the overlay, copied out under the lock when it changed */
        SDL_LockMutex(drawn_lock);
        if (ov_serial != ov_seen) {
            ov_seen = ov_serial, ow = ov_w, oh = ov_h, ov_new = 1;
            size_t n = (size_t)ow * oh;
            if (n > ov_have) SDL_free(ov_copy), ov_copy = SDL_malloc(n * 4), ov_have = ov_copy ? n : 0;
            if (n && n <= ov_have) SDL_memcpy(ov_copy, ov_px, n * 4);
            else ow = oh = 0;
        }
        SDL_UnlockMutex(drawn_lock);
        if (ov_new) {
            ov_on = ow > 0;
            if (ov_on) glBindTexture(GL_TEXTURE_2D, tex[2]), glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ow, oh, 0, GL_RGBA, GL_UNSIGNED_BYTE, ov_copy);
        }
        int pic = have_pic && (!SDL_GetAtomicInt(&tv) || SDL_GetAtomicInt(&tv_bottom)); /* TV mode: the pad alone, on black (Top screen: over the bottom screen) */
        if (!pic && !ov_on) continue;
        EGLint sw = 0, sh = 0;
        eglQuerySurface(dpy, surf, EGL_WIDTH, &sw);
        eglQuerySurface(dpy, surf, EGL_HEIGHT, &sh);
        SDL_SetAtomicInt(&surf_w, sw), SDL_SetAtomicInt(&surf_h, sh);
        SDL_FRect r = fit_aspect((float)sw, (float)sh, 256, 192, filter == GL_NEAREST);
        SDL_LockMutex(drawn_lock);
        drawn_at = pic ? r : (SDL_FRect){0}; /* for the touches (TV mode: none on the bottom screen) */
        SDL_UnlockMutex(drawn_lock);
        glViewport(0, 0, sw, sh);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        if (pic) {
        glViewport((GLint)r.x, (GLint)(sh - r.y - r.h), (GLsizei)r.w, (GLsizei)r.h);
        float n = enlarge == SD_AUTO ? SDL_max(SDL_ceilf(r.h / (float)pic_h), 1.0f) : (float)enlarge;
        glUseProgram(n > 1 ? sharp : prog);
        if (n > 1) glUniform2f(at_size, (float)pic_w, (float)pic_h), glUniform1f(at_n, n);
        glDisable(GL_BLEND);
        glBindTexture(GL_TEXTURE_2D, tex[0]);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glUseProgram(prog);
        }
        if (pic && k) { /* the HD layer over its part (premultiplied: opaque or clear) */
            float sx = r.w / 256, sy = r.h / 192;
            glViewport((GLint)(r.x + part.x * sx), (GLint)(sh - r.y - (part.y + part.h) * sy), (GLsizei)(part.w * sx), (GLsizei)(part.h * sy));
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            glBindTexture(GL_TEXTURE_2D, tex[1]);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            glViewport((GLint)r.x, (GLint)(sh - r.y - r.h), (GLsizei)r.w, (GLsizei)r.h);
        }
        if (pic && lcd) { /* the grid multiplied in */
            glEnable(GL_BLEND);
            glBlendFunc(GL_DST_COLOR, GL_ZERO);
            glUseProgram(grid);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
        if (ov_on) { /* the overlay over the whole surface (premultiplied) */
            glViewport(0, 0, sw, sh);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            glUseProgram(prog);
            glBindTexture(GL_TEXTURE_2D, tex[2]);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
        eglSwapBuffers(dpy, surf); /* waits for this display only */
    }
    SDL_free(ov_copy);
    glDeleteTextures(3, tex);
    glDeleteProgram(prog);
    glDeleteProgram(grid);
    glDeleteProgram(sharp);
done:
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (ctx != EGL_NO_CONTEXT) eglDestroyContext(dpy, ctx);
    if (surf != EGL_NO_SURFACE) eglDestroySurface(dpy, surf);
    return 0;
}

static void stop(void) {
    if (!thread) return;
    SDL_SetAtomicInt(&on, 0);
    SDL_SetAtomicInt(&touch_down, 0);
    SDL_LockMutex(drawn_lock);
    drawn_at = (SDL_FRect){0, 0, 0, 0};
    SDL_UnlockMutex(drawn_lock);
    sd_close(); /* the drawer's sd_take returns NULL; a submit under way finishes first (the lock) */
    SDL_WaitThread(thread, NULL); /* before the surface goes: Android's surfaceDestroyed waits for this */
    thread = NULL;
    ANativeWindow_release(window);
    window = NULL;
    sd_free();
    SDL_LockMutex(drawn_lock);
    SDL_free(ov_px), ov_px = NULL, ov_w = ov_h = 0;
    SDL_UnlockMutex(drawn_lock);
    SDL_SetAtomicInt(&surf_w, 0), SDL_SetAtomicInt(&surf_h, 0);
    rt_log("second display: stopped");
}

JNIEXPORT void JNICALL Java_org_eggoftime_EggActivity_nativeSecondTouch(JNIEnv *env, jclass cls, jboolean down, jfloat x, jfloat y) {
    (void)env, (void)cls;
    int px = 0, py = 0, in = 0;
    if (down && drawn_lock) {
        SDL_LockMutex(drawn_lock);
        in = sd_map_touch(drawn_at, x, y, &px, &py);
        SDL_UnlockMutex(drawn_lock);
    }
    if (in) SDL_SetAtomicInt(&touch_at, px | py << 16);
    SDL_SetAtomicInt(&touch_down, in);
}

JNIEXPORT void JNICALL Java_org_eggoftime_EggActivity_nativeTvMode(JNIEnv *env, jclass cls, jboolean tv_on) {
    (void)env, (void)cls;
    SDL_SetAtomicInt(&tv, tv_on != 0);
    rt_log("second display: TV mode %s", tv_on ? "on" : "off");
}

JNIEXPORT void JNICALL Java_org_eggoftime_EggActivity_nativePhoneTouch(JNIEnv *env, jclass cls, jint action, jint id, jfloat x, jfloat y,
                                                                      jfloat w, jfloat h) {
    (void)env, (void)cls;
    static const Uint32 types[3] = {SDL_EVENT_FINGER_DOWN, SDL_EVENT_FINGER_MOTION, SDL_EVENT_FINGER_UP};
    if (action < 0 || action > 2 || w <= 0 || h <= 0) return;
    SDL_Event e = {0};
    e.type = types[action];
    e.tfinger.touchID = SD_PHONE_TOUCH, e.tfinger.fingerID = (SDL_FingerID)id + 1;
    e.tfinger.x = SDL_clamp(x / w, 0.0f, 1.0f), e.tfinger.y = SDL_clamp(y / h, 0.0f, 1.0f);
    e.tfinger.pressure = action == 2 ? 0.0f : 1.0f;
    SDL_PushEvent(&e);
}

JNIEXPORT void JNICALL Java_org_eggoftime_EggActivity_nativeSecondSurface(JNIEnv *env, jclass cls, jobject surface) {
    (void)cls;
    stop();
    if (!surface) return;
    if (!drawn_lock) drawn_lock = SDL_CreateMutex();
    if (!drawn_lock || !sd_open() || !(window = ANativeWindow_fromSurface(env, surface))) return;
    SDL_SetAtomicInt(&on, 1); /* before the thread: a failed EGL start turns it off for good */
    if (!(thread = SDL_CreateThread(draw_thread, "second display", NULL))) {
        SDL_SetAtomicInt(&on, 0);
        sd_close();
        ANativeWindow_release(window);
        window = NULL;
    }
}

#else
int second_display_on(void) { return 0; }
int second_display_tv(void) { return 0; }
int second_display_moved(void) { return 0; }
void second_display_tv_bottom(int show) { (void)show; }
void second_display_finger(const SDL_Event *e, int pad_owned) { (void)e, (void)pad_owned; }
void second_display_size(int *w, int *h) { *w = *h = 0; }
SDL_FRect second_display_picture(void) { return (SDL_FRect){0, 0, 0, 0}; }
void second_display_overlay(const uint32_t *px, int w, int h) { (void)px, (void)w, (void)h; }
void second_display_submit(const uint32_t *px, int w, int h, int enlarge, const uint32_t *hd, int k, SDL_Rect hd_rect, int lcd) {
    (void)px, (void)w, (void)h, (void)enlarge, (void)hd, (void)k, (void)hd_rect, (void)lcd;
}
int second_display_touch(int *x, int *y) { (void)x, (void)y; return 0; }
#endif
