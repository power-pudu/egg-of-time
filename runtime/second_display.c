/* The second display: see second_display.h. Java (EggActivity) finds a presentation display, shows a Presentation with a
 * SurfaceView there and passes its surface here (nativeSecondSurface; null when it goes). A thread then owns an EGL
 * context on that surface (OpenGL ES 2) and draws each new picture the display thread submits, fitted to the display
 * with black bars. SDL's context stays the display thread's; this one is only ever current on its own thread. */
#include "second_display.h"

#include <SDL3/SDL.h>

#include "screen_fit.h"

int sd_map_touch(SDL_FRect pic, float x, float y, int *px, int *py) { return fit_point(pic, 256, 192, x, y, px, py); }

#ifdef __ANDROID__
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include "rt.h"

static SDL_AtomicInt on;
static SDL_Mutex *lock;
static SDL_Condition *wake;
static SDL_Thread *thread;
static ANativeWindow *window;
static uint32_t *pic, *hd_pic; /* the latest picture and its HD layer (under lock) */
static int pic_w, pic_h, pic_linear, pic_new, hd_k, pic_lcd, quit;
static SDL_Rect hd_at;
static size_t pic_have, hd_have;
static SDL_FRect drawn_at;            /* where the picture was last drawn (surface pixels from the top left; under lock) */
static SDL_AtomicInt touch_down, touch_at; /* the finger: down on the picture, and its point (x | y << 16) */

int second_display_touch(int *x, int *y) {
    if (!SDL_GetAtomicInt(&on) || !SDL_GetAtomicInt(&touch_down)) return 0;
    int at = SDL_GetAtomicInt(&touch_at);
    *x = at & 0xFFFF, *y = at >> 16;
    return 1;
}

int second_display_on(void) { return SDL_GetAtomicInt(&on); }

/* *buf with room for n pixels (grown when short); 0 if it cannot be. */
static int room(uint32_t **buf, size_t *have, size_t n) {
    if (*have >= n) return 1;
    SDL_free(*buf);
    *buf = SDL_malloc(n * 4);
    *have = *buf ? n : 0;
    return *buf != NULL;
}

void second_display_submit(const uint32_t *px, int w, int h, int linear, const uint32_t *hd, int k, SDL_Rect hd_rect, int lcd) {
    if (!SDL_GetAtomicInt(&on) || !lock) return;
    SDL_LockMutex(lock);
    size_t hd_n = hd ? (size_t)hd_rect.w * k * hd_rect.h * k : 0;
    if (room(&pic, &pic_have, (size_t)w * h)) {
        SDL_memcpy(pic, px, (size_t)w * h * 4);
        hd_k = hd && room(&hd_pic, &hd_have, hd_n) ? k : 0;
        if (hd_k) SDL_memcpy(hd_pic, hd, hd_n * 4), hd_at = hd_rect;
        pic_w = w, pic_h = h, pic_linear = linear, pic_lcd = lcd, pic_new = 1;
        SDL_SignalCondition(wake);
    }
    SDL_UnlockMutex(lock);
}

static GLuint shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    return s;
}

static int draw_thread(void *unused) {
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
        SDL_SetAtomicInt(&on, 0); /* the main window shows the layout again */
        goto done;
    }
    static const char *vs = "attribute vec2 p; varying vec2 t;"
                            "void main() { t = vec2(p.x, -p.y) * 0.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); }";
    /* LCD: the DS pixel grid (as display.c's lcd_grid): per screen pixel, a scanline factor times a subpixel stripe
     * factor per channel; multiplied into what is drawn. t: the place in the 256 x 192 picture. */
    static const char *lcd_fs = "precision mediump float; varying vec2 t;"
                                "void main() { vec2 f = fract(t * vec2(256.0, 192.0)) * 6.2831853;"
                                "float row = (16.0 + sin(f.y)) / 17.0;"
                                "vec3 ph = vec3(1.5707963, 1.5707963 - 2.0943951, 1.5707963 - 4.1887902);"
                                "gl_FragColor = vec4(row * (4.0 + sin(f.x + ph)) / 5.0, 1.0); }";
    GLuint prog = glCreateProgram(), grid = glCreateProgram();
    glAttachShader(prog, shader(GL_VERTEX_SHADER, vs));
    glAttachShader(prog, shader(GL_FRAGMENT_SHADER, "precision mediump float; varying vec2 t; uniform sampler2D s;"
                                                    "void main() { gl_FragColor = texture2D(s, t); }"));
    glAttachShader(grid, shader(GL_VERTEX_SHADER, vs));
    glAttachShader(grid, shader(GL_FRAGMENT_SHADER, lcd_fs));
    glBindAttribLocation(prog, 0, "p");
    glBindAttribLocation(grid, 0, "p");
    glLinkProgram(prog);
    glLinkProgram(grid);
    static const GLfloat quad[] = {-1, -1, 1, -1, -1, 1, 1, 1};
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, quad);
    glEnableVertexAttribArray(0);
    GLuint tex[2]; /* the picture, its HD layer */
    glGenTextures(2, tex);
    for (int i = 0; i < 2; i++) {
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); /* the HD layer: smooth, as the main window's */
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
    rt_log("second display: drawing on %d x %d", ANativeWindow_getWidth(window), ANativeWindow_getHeight(window));
    for (;;) {
        SDL_LockMutex(lock);
        while (!pic_new && !quit) SDL_WaitCondition(wake, lock);
        if (quit) {
            SDL_UnlockMutex(lock);
            break;
        }
        int filter = pic_linear ? GL_LINEAR : GL_NEAREST, k = hd_k, lcd = pic_lcd;
        SDL_Rect part = hd_at;
        glBindTexture(GL_TEXTURE_2D, tex[0]); /* ABGR words: R, G, B, A bytes */
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, pic_w, pic_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pic);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        if (k) glBindTexture(GL_TEXTURE_2D, tex[1]), glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, part.w * k, part.h * k, 0, GL_RGBA, GL_UNSIGNED_BYTE, hd_pic);
        pic_new = 0;
        SDL_UnlockMutex(lock);
        EGLint sw = 0, sh = 0;
        eglQuerySurface(dpy, surf, EGL_WIDTH, &sw);
        eglQuerySurface(dpy, surf, EGL_HEIGHT, &sh);
        SDL_FRect r = fit_aspect((float)sw, (float)sh, 256, 192, filter == GL_NEAREST);
        SDL_LockMutex(lock);
        drawn_at = r; /* for the touches */
        SDL_UnlockMutex(lock);
        glViewport(0, 0, sw, sh);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glViewport((GLint)r.x, (GLint)(sh - r.y - r.h), (GLsizei)r.w, (GLsizei)r.h);
        glUseProgram(prog);
        glDisable(GL_BLEND);
        glBindTexture(GL_TEXTURE_2D, tex[0]);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        if (k) { /* the HD layer over its part (premultiplied: opaque or clear) */
            float sx = r.w / 256, sy = r.h / 192;
            glViewport((GLint)(r.x + part.x * sx), (GLint)(sh - r.y - (part.y + part.h) * sy), (GLsizei)(part.w * sx), (GLsizei)(part.h * sy));
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            glBindTexture(GL_TEXTURE_2D, tex[1]);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            glViewport((GLint)r.x, (GLint)(sh - r.y - r.h), (GLsizei)r.w, (GLsizei)r.h);
        }
        if (lcd) { /* the grid multiplied in */
            glEnable(GL_BLEND);
            glBlendFunc(GL_DST_COLOR, GL_ZERO);
            glUseProgram(grid);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
        eglSwapBuffers(dpy, surf); /* waits for this display only */
    }
    glDeleteTextures(2, tex);
    glDeleteProgram(prog);
    glDeleteProgram(grid);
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
    SDL_LockMutex(lock);
    drawn_at = (SDL_FRect){0, 0, 0, 0};
    quit = 1;
    SDL_SignalCondition(wake);
    SDL_UnlockMutex(lock);
    SDL_WaitThread(thread, NULL); /* before the surface goes: Android's surfaceDestroyed waits for this */
    thread = NULL;
    ANativeWindow_release(window);
    window = NULL;
    SDL_free(pic);
    SDL_free(hd_pic);
    pic = hd_pic = NULL, pic_have = hd_have = 0, pic_new = 0;
    rt_log("second display: stopped");
}

JNIEXPORT void JNICALL Java_org_eggoftime_EggActivity_nativeSecondTouch(JNIEnv *env, jclass cls, jboolean down, jfloat x, jfloat y) {
    (void)env, (void)cls;
    int px = 0, py = 0, in = 0;
    if (down && lock) {
        SDL_LockMutex(lock);
        in = sd_map_touch(drawn_at, x, y, &px, &py);
        SDL_UnlockMutex(lock);
    }
    if (in) SDL_SetAtomicInt(&touch_at, px | py << 16);
    SDL_SetAtomicInt(&touch_down, in);
}

JNIEXPORT void JNICALL Java_org_eggoftime_EggActivity_nativeSecondSurface(JNIEnv *env, jclass cls, jobject surface) {
    (void)cls;
    stop();
    if (!surface) return;
    if (!lock) lock = SDL_CreateMutex(), wake = SDL_CreateCondition();
    if (!lock || !wake || !(window = ANativeWindow_fromSurface(env, surface))) return;
    quit = 0;
    if (!(thread = SDL_CreateThread(draw_thread, "second display", NULL))) {
        ANativeWindow_release(window);
        window = NULL;
        return;
    }
    SDL_SetAtomicInt(&on, 1);
}

#else
int second_display_on(void) { return 0; }
void second_display_submit(const uint32_t *px, int w, int h, int linear, const uint32_t *hd, int k, SDL_Rect hd_rect, int lcd) {
    (void)px, (void)w, (void)h, (void)linear, (void)hd, (void)k, (void)hd_rect, (void)lcd;
}
int second_display_touch(int *x, int *y) { (void)x, (void)y; return 0; }
#endif
