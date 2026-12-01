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
static uint32_t *pic;          /* the latest picture (under lock) */
static int pic_w, pic_h, pic_linear, pic_new, quit;
static size_t pic_have;
static SDL_FRect drawn_at;            /* where the picture was last drawn (surface pixels from the top left; under lock) */
static SDL_AtomicInt touch_down, touch_at; /* the finger: down on the picture, and its point (x | y << 16) */

int second_display_touch(int *x, int *y) {
    if (!SDL_GetAtomicInt(&on) || !SDL_GetAtomicInt(&touch_down)) return 0;
    int at = SDL_GetAtomicInt(&touch_at);
    *x = at & 0xFFFF, *y = at >> 16;
    return 1;
}

int second_display_on(void) { return SDL_GetAtomicInt(&on); }

void second_display_submit(const uint32_t *px, int w, int h, int linear) {
    if (!SDL_GetAtomicInt(&on) || !lock) return;
    SDL_LockMutex(lock);
    size_t need = (size_t)w * h;
    if (pic_have < need) {
        SDL_free(pic);
        pic = SDL_malloc(need * 4);
        pic_have = pic ? need : 0;
    }
    if (pic) {
        SDL_memcpy(pic, px, need * 4);
        pic_w = w, pic_h = h, pic_linear = linear, pic_new = 1;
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
    GLuint prog = glCreateProgram();
    glAttachShader(prog, shader(GL_VERTEX_SHADER, "attribute vec2 p; varying vec2 t;"
                                                  "void main() { t = vec2(p.x, 1.0 - p.y) * 0.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); }"));
    glAttachShader(prog, shader(GL_FRAGMENT_SHADER, "precision mediump float; varying vec2 t; uniform sampler2D s;"
                                                    "void main() { gl_FragColor = texture2D(s, t); }"));
    glBindAttribLocation(prog, 0, "p");
    glLinkProgram(prog);
    glUseProgram(prog);
    static const GLfloat quad[] = {-1, -1, 1, -1, -1, 1, 1, 1};
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, quad);
    glEnableVertexAttribArray(0);
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    rt_log("second display: drawing on %d x %d", ANativeWindow_getWidth(window), ANativeWindow_getHeight(window));
    for (;;) {
        SDL_LockMutex(lock);
        while (!pic_new && !quit) SDL_WaitCondition(wake, lock);
        if (quit) {
            SDL_UnlockMutex(lock);
            break;
        }
        int w = pic_w, h = pic_h, filter = pic_linear ? GL_LINEAR : GL_NEAREST;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pic); /* ABGR words: R, G, B, A bytes */
        pic_new = 0;
        SDL_UnlockMutex(lock);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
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
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        eglSwapBuffers(dpy, surf); /* waits for this display only */
    }
    glDeleteTextures(1, &tex);
    glDeleteProgram(prog);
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
    pic = NULL, pic_have = 0, pic_new = 0;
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
void second_display_submit(const uint32_t *px, int w, int h, int linear) { (void)px, (void)w, (void)h, (void)linear; }
int second_display_touch(int *x, int *y) { (void)x, (void)y; return 0; }
#endif
