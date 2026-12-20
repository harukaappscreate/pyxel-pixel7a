// Android NDK backend implementing the `pyxel_port_*` C ABI and JNI bridge
// for Stage 2 (EGL + OpenGL ES 3.0 display, AAudio audio, multi-touch input).

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <jni.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define TAG "PyxelStage2"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

// Key codes matching Pyxel v3.0.8 src/platform/key.rs
#define PYXEL_KEY_SPACE 0x20u
#define PYXEL_KEY_RIGHT 0x4000004Fu
#define PYXEL_KEY_LEFT  0x40000050u

typedef struct {
    bool pressed;
    int32_t x;
    int32_t y;
} PortTouch;

// Implemented in Rust
extern void pyxel_port_audio_fill(int16_t* buf, uint32_t len);
extern void pyxel_android_game_main(void);
extern void pyxel_android_request_quit(void);

// Surface & EGL state (guarded by g_surface_mutex)
static pthread_mutex_t g_surface_mutex = PTHREAD_MUTEX_INITIALIZER;
static ANativeWindow* g_window = NULL;
static int32_t g_win_w = 2400;
static int32_t g_win_h = 1080;
static bool g_surface_dirty = false;

static EGLDisplay g_egl_display = EGL_NO_DISPLAY;
static EGLContext g_egl_context = EGL_NO_CONTEXT;
static EGLSurface g_egl_surface = EGL_NO_SURFACE;
static EGLConfig g_egl_config = NULL;
static GLuint g_program = 0;
static GLuint g_texture = 0;
static GLuint g_vao = 0;
static GLuint g_vbo = 0;
static uint32_t g_tex_w = 0;
static uint32_t g_tex_h = 0;
static uint8_t* g_rgba_buf = NULL;
static size_t g_rgba_cap = 0;
static bool g_first_frame_logged = false;
static uint32_t g_frames_presented = 0;

// Input state (guarded by g_input_mutex)
static pthread_mutex_t g_input_mutex = PTHREAD_MUTEX_INITIALIZER;
static PortTouch g_touch = {false, 0, 0};
static uint32_t g_keys[8];
static uint32_t g_key_count = 0;

// Audio state
static pthread_mutex_t g_audio_mutex = PTHREAD_MUTEX_INITIALIZER;
static AAudioStream* g_audio_stream = NULL;
static volatile bool g_audio_paused = true;
static volatile uint32_t g_audio_callbacks = 0;
static volatile uint32_t g_audio_nonzero_callbacks = 0;

// Game thread state
static pthread_mutex_t g_thread_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_game_thread;
static bool g_game_running = false;

static uint64_t g_start_ns = 0;

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

uint32_t pyxel_port_ticks_ms(void) {
    if (g_start_ns == 0) {
        g_start_ns = now_ns();
    }
    return (uint32_t)((now_ns() - g_start_ns) / 1000000ULL);
}

void pyxel_port_delay_ms(uint32_t ms) {
    if (ms == 0) {
        return;
    }
    struct timespec req;
    req.tv_sec = ms / 1000u;
    req.tv_nsec = (long)(ms % 1000u) * 1000000L;
    nanosleep(&req, NULL);
}

void pyxel_port_display_size(uint32_t* width, uint32_t* height) {
    pthread_mutex_lock(&g_surface_mutex);
    *width = (g_win_w > 0) ? (uint32_t)g_win_w : 2400u;
    *height = (g_win_h > 0) ? (uint32_t)g_win_h : 1080u;
    pthread_mutex_unlock(&g_surface_mutex);
}

void pyxel_port_set_title(const char* title) {
    if (title != NULL) {
        LOGI("Window title: %s", title);
    }
}

void port_android_log(const char* msg) {
    if (msg != NULL) {
        LOGI("%s", msg);
    }
}

// --- OpenGL ES 3.0 shaders ---

static const char* kVertSrc =
    "#version 300 es\n"
    "layout(location = 0) in vec2 aPos;\n"
    "layout(location = 1) in vec2 aUv;\n"
    "out vec2 vUv;\n"
    "void main() {\n"
    "    vUv = aUv;\n"
    "    gl_Position = vec4(aPos, 0.0, 1.0);\n"
    "}\n";

static const char* kFragSrc =
    "#version 300 es\n"
    "precision mediump float;\n"
    "in vec2 vUv;\n"
    "uniform sampler2D uTex;\n"
    "out vec4 fragColor;\n"
    "void main() {\n"
    "    fragColor = texture(uTex, vUv);\n"
    "}\n";

static GLuint compile_shader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        LOGE("Shader compile error: %s", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static void destroy_gl_objects(void) {
    if (g_vbo) { glDeleteBuffers(1, &g_vbo); g_vbo = 0; }
    if (g_vao) { glDeleteVertexArrays(1, &g_vao); g_vao = 0; }
    if (g_texture) { glDeleteTextures(1, &g_texture); g_texture = 0; }
    if (g_program) { glDeleteProgram(g_program); g_program = 0; }
    g_tex_w = 0;
    g_tex_h = 0;
}

static void destroy_egl_surface_locked(void) {
    if (g_egl_display != EGL_NO_DISPLAY) {
        eglMakeCurrent(g_egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (g_egl_surface != EGL_NO_SURFACE) {
            eglDestroySurface(g_egl_display, g_egl_surface);
            g_egl_surface = EGL_NO_SURFACE;
        }
    }
}

static void destroy_egl_all_locked(void) {
    if (g_egl_display != EGL_NO_DISPLAY) {
        if (g_egl_context != EGL_NO_CONTEXT && g_egl_surface != EGL_NO_SURFACE) {
            eglMakeCurrent(g_egl_display, g_egl_surface, g_egl_surface, g_egl_context);
            destroy_gl_objects();
        }
        eglMakeCurrent(g_egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (g_egl_surface != EGL_NO_SURFACE) {
            eglDestroySurface(g_egl_display, g_egl_surface);
            g_egl_surface = EGL_NO_SURFACE;
        }
        if (g_egl_context != EGL_NO_CONTEXT) {
            eglDestroyContext(g_egl_display, g_egl_context);
            g_egl_context = EGL_NO_CONTEXT;
        }
        eglTerminate(g_egl_display);
        g_egl_display = EGL_NO_DISPLAY;
    }
    g_egl_config = NULL;
    g_first_frame_logged = false;
}

static bool init_gl_objects(void) {
    if (g_program != 0) {
        return true;
    }
    GLuint vs = compile_shader(GL_VERTEX_SHADER, kVertSrc);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, kFragSrc);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }
    g_program = glCreateProgram();
    glAttachShader(g_program, vs);
    glAttachShader(g_program, fs);
    glLinkProgram(g_program);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(g_program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetProgramInfoLog(g_program, sizeof(log), NULL, log);
        LOGE("Program link error: %s", log);
        glDeleteProgram(g_program);
        g_program = 0;
        return false;
    }

    // Pyxel row 0 is top; GL NDC y=+1 is top -> map top to v=0, bottom to v=1.
    static const float verts[] = {
        -1.0f, -1.0f, 0.0f, 1.0f,
         1.0f, -1.0f, 1.0f, 1.0f,
        -1.0f,  1.0f, 0.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 0.0f,
    };
    glGenVertexArrays(1, &g_vao);
    glBindVertexArray(g_vao);
    glGenBuffers(1, &g_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));

    glGenTextures(1, &g_texture);
    glBindTexture(GL_TEXTURE_2D, g_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glUseProgram(g_program);
    glUniform1i(glGetUniformLocation(g_program, "uTex"), 0);
    return true;
}

static bool ensure_egl_locked(void) {
    if (g_window == NULL) {
        return false;
    }

    if (g_egl_display == EGL_NO_DISPLAY) {
        g_egl_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (g_egl_display == EGL_NO_DISPLAY || !eglInitialize(g_egl_display, NULL, NULL)) {
            LOGE("eglInitialize failed: 0x%x", eglGetError());
            g_egl_display = EGL_NO_DISPLAY;
            return false;
        }
        const EGLint cfg_attribs[] = {
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
            EGL_RED_SIZE, 8,
            EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE, 8,
            EGL_ALPHA_SIZE, 8,
            EGL_NONE,
        };
        EGLint num_cfg = 0;
        if (!eglChooseConfig(g_egl_display, cfg_attribs, &g_egl_config, 1, &num_cfg) || num_cfg == 0) {
            LOGE("eglChooseConfig failed: 0x%x", eglGetError());
            eglTerminate(g_egl_display);
            g_egl_display = EGL_NO_DISPLAY;
            return false;
        }
        const EGLint ctx_attribs[] = {
            EGL_CONTEXT_CLIENT_VERSION, 3,
            EGL_NONE,
        };
        g_egl_context = eglCreateContext(g_egl_display, g_egl_config, EGL_NO_CONTEXT, ctx_attribs);
        if (g_egl_context == EGL_NO_CONTEXT) {
            LOGE("eglCreateContext failed: 0x%x", eglGetError());
            eglTerminate(g_egl_display);
            g_egl_display = EGL_NO_DISPLAY;
            return false;
        }
        LOGI("EGL/GLES3 initialized");
    }

    if (g_surface_dirty || g_egl_surface == EGL_NO_SURFACE) {
        destroy_egl_surface_locked();
        g_egl_surface = eglCreateWindowSurface(g_egl_display, g_egl_config, g_window, NULL);
        if (g_egl_surface == EGL_NO_SURFACE) {
            LOGE("eglCreateWindowSurface failed: 0x%x", eglGetError());
            return false;
        }
        if (!eglMakeCurrent(g_egl_display, g_egl_surface, g_egl_surface, g_egl_context)) {
            LOGE("eglMakeCurrent failed: 0x%x", eglGetError());
            destroy_egl_surface_locked();
            return false;
        }
        eglSwapInterval(g_egl_display, 0);
        g_surface_dirty = false;
        if (!init_gl_objects()) {
            return false;
        }
        EGLint sw = 0, sh = 0;
        eglQuerySurface(g_egl_display, g_egl_surface, EGL_WIDTH, &sw);
        eglQuerySurface(g_egl_display, g_egl_surface, EGL_HEIGHT, &sh);
        if (sw > 0 && sh > 0) {
            g_win_w = sw;
            g_win_h = sh;
        }
        LOGI("EGL surface ready %dx%d renderer=%s", g_win_w, g_win_h,
             (const char*)glGetString(GL_RENDERER));
    }
    return true;
}

void pyxel_port_present(
    const uint8_t* indices,
    uint32_t width,
    uint32_t height,
    const uint32_t* palette,
    uint32_t num_colors,
    int32_t screen_x,
    int32_t screen_y,
    float screen_scale
) {
    pthread_mutex_lock(&g_surface_mutex);
    if (!ensure_egl_locked()) {
        pthread_mutex_unlock(&g_surface_mutex);
        return;
    }

    size_t pixels = (size_t)width * (size_t)height;
    size_t needed = pixels * 4;
    if (needed > g_rgba_cap) {
        uint8_t* next = (uint8_t*)realloc(g_rgba_buf, needed);
        if (!next) {
            pthread_mutex_unlock(&g_surface_mutex);
            return;
        }
        g_rgba_buf = next;
        g_rgba_cap = needed;
    }

    for (size_t i = 0; i < pixels; i++) {
        uint32_t ci = indices[i];
        uint32_t rgb = (ci < num_colors) ? palette[ci] : 0u;
        g_rgba_buf[i * 4 + 0] = (uint8_t)((rgb >> 16) & 0xFFu);
        g_rgba_buf[i * 4 + 1] = (uint8_t)((rgb >> 8) & 0xFFu);
        g_rgba_buf[i * 4 + 2] = (uint8_t)(rgb & 0xFFu);
        g_rgba_buf[i * 4 + 3] = 0xFFu;
    }

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_texture);
    if (g_tex_w != width || g_tex_h != height) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, (GLsizei)width, (GLsizei)height,
                     0, GL_RGBA, GL_UNSIGNED_BYTE, g_rgba_buf);
        g_tex_w = width;
        g_tex_h = height;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, (GLsizei)width, (GLsizei)height,
                        GL_RGBA, GL_UNSIGNED_BYTE, g_rgba_buf);
    }

    // Clear full letterbox area
    glViewport(0, 0, g_win_w, g_win_h);
    glClearColor(0.05f, 0.05f, 0.08f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    int32_t scaled_w = (int32_t)((float)width * screen_scale);
    int32_t scaled_h = (int32_t)((float)height * screen_scale);
    if (scaled_w <= 0 || scaled_h <= 0) {
        scaled_w = g_win_w;
        scaled_h = g_win_h;
        screen_x = 0;
        screen_y = 0;
    }
    int32_t gl_y = g_win_h - screen_y - scaled_h;
    glViewport(screen_x, gl_y, scaled_w, scaled_h);

    glUseProgram(g_program);
    glBindVertexArray(g_vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    if (!eglSwapBuffers(g_egl_display, g_egl_surface)) {
        EGLint err = eglGetError();
        LOGW("eglSwapBuffers failed: 0x%x", err);
        if (err == EGL_BAD_SURFACE) {
            destroy_egl_surface_locked();
        }
    }

    g_frames_presented++;
    if (!g_first_frame_logged) {
        g_first_frame_logged = true;
        LOGI("GLES3 first frame presented: pyxel=%ux%u window=%dx%d pos=(%d,%d) scale=%.2f",
             width, height, g_win_w, g_win_h, screen_x, screen_y, screen_scale);
    }

    pthread_mutex_unlock(&g_surface_mutex);
}

// --- Input ---

bool pyxel_port_read_touch(PortTouch* touch) {
    pthread_mutex_lock(&g_input_mutex);
    *touch = g_touch;
    pthread_mutex_unlock(&g_input_mutex);
    return true;
}

uint32_t pyxel_port_read_keys(uint32_t* keys, uint32_t max_keys) {
    pthread_mutex_lock(&g_input_mutex);
    uint32_t n = g_key_count < max_keys ? g_key_count : max_keys;
    for (uint32_t i = 0; i < n; i++) {
        keys[i] = g_keys[i];
    }
    pthread_mutex_unlock(&g_input_mutex);
    return n;
}

// --- AAudio ---

static aaudio_data_callback_result_t aaudio_data_callback(
    AAudioStream* stream,
    void* user_data,
    void* audio_data,
    int32_t num_frames
) {
    (void)stream;
    (void)user_data;
    int16_t* out = (int16_t*)audio_data;
    if (g_audio_paused || num_frames <= 0) {
        memset(out, 0, (size_t)num_frames * sizeof(int16_t));
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }

    pthread_mutex_lock(&g_audio_mutex);
    pyxel_port_audio_fill(out, (uint32_t)num_frames);
    pthread_mutex_unlock(&g_audio_mutex);

    uint32_t cb = ++g_audio_callbacks;
    bool nonzero = false;
    for (int32_t i = 0; i < num_frames; i++) {
        if (out[i] != 0) {
            nonzero = true;
            break;
        }
    }
    if (nonzero) {
        uint32_t nz = ++g_audio_nonzero_callbacks;
        if (nz == 1) {
            LOGI("AAudio first non-zero audio buffer filled (callback=%u frames=%d)", cb, num_frames);
        }
    }
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

bool pyxel_port_audio_start(uint32_t sample_rate, uint32_t buffer_size) {
    (void)buffer_size;
    AAudioStreamBuilder* builder = NULL;
    aaudio_result_t res = AAudio_createStreamBuilder(&builder);
    if (res != AAUDIO_OK || !builder) {
        LOGE("AAudio_createStreamBuilder failed: %d", res);
        return false;
    }

    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setChannelCount(builder, 1);
    AAudioStreamBuilder_setSampleRate(builder, (int32_t)sample_rate);
    AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setUsage(builder, AAUDIO_USAGE_GAME);
    AAudioStreamBuilder_setDataCallback(builder, aaudio_data_callback, NULL);

    AAudioStream* stream = NULL;
    res = AAudioStreamBuilder_openStream(builder, &stream);
    AAudioStreamBuilder_delete(builder);
    if (res != AAUDIO_OK || !stream) {
        LOGE("AAudioStreamBuilder_openStream failed: %d", res);
        return false;
    }

    g_audio_paused = false;
    res = AAudioStream_requestStart(stream);
    if (res != AAUDIO_OK) {
        LOGE("AAudioStream_requestStart failed: %d", res);
        AAudioStream_close(stream);
        return false;
    }

    g_audio_stream = stream;
    LOGI("AAudio started reqRate=%u actualRate=%d ch=%d burst=%d cap=%d",
         sample_rate,
         AAudioStream_getSampleRate(stream),
         AAudioStream_getChannelCount(stream),
         AAudioStream_getFramesPerBurst(stream),
         AAudioStream_getBufferCapacityInFrames(stream));
    return true;
}

void pyxel_port_audio_pause(bool paused) {
    g_audio_paused = paused;
}

void pyxel_port_audio_stop(void) {
    // Do NOT hold g_audio_mutex while stopping/closing (prevents callback deadlock).
    g_audio_paused = true;
    AAudioStream* stream = g_audio_stream;
    g_audio_stream = NULL;
    if (stream) {
        AAudioStream_requestStop(stream);
        AAudioStream_close(stream);
        LOGI("AAudio stopped (callbacks=%u nonzero=%u)", g_audio_callbacks, g_audio_nonzero_callbacks);
    }
}

void pyxel_port_audio_lock(void) {
    pthread_mutex_lock(&g_audio_mutex);
}

void pyxel_port_audio_unlock(void) {
    pthread_mutex_unlock(&g_audio_mutex);
}

// --- Game thread ---

static void* game_thread_entry(void* arg) {
    (void)arg;
    LOGI("Pyxel game thread started");
    pyxel_android_game_main();
    pthread_mutex_lock(&g_surface_mutex);
    destroy_egl_all_locked();
    pthread_mutex_unlock(&g_surface_mutex);
    LOGI("Pyxel game thread exited (frames=%u)", g_frames_presented);
    return NULL;
}

// --- Bridge functions called by Rust JNI exports ---

void port_android_jni_surface_created(JNIEnv* env, jobject thiz, jobject surface, jint width, jint height) {
    (void)thiz;
    ANativeWindow* win = ANativeWindow_fromSurface(env, surface);
    pthread_mutex_lock(&g_surface_mutex);
    if (g_window) {
        ANativeWindow_release(g_window);
    }
    g_window = win;
    if (width > 0 && height > 0) {
        g_win_w = width;
        g_win_h = height;
    }
    g_surface_dirty = true;
    pthread_mutex_unlock(&g_surface_mutex);
    LOGI("Surface created %dx%d", g_win_w, g_win_h);
}

void port_android_jni_surface_changed(JNIEnv* env, jobject thiz, jint width, jint height) {
    (void)env;
    (void)thiz;
    pthread_mutex_lock(&g_surface_mutex);
    if (width > 0 && height > 0) {
        g_win_w = width;
        g_win_h = height;
    }
    g_surface_dirty = true;
    pthread_mutex_unlock(&g_surface_mutex);
    LOGI("Surface changed %dx%d", g_win_w, g_win_h);
}

void port_android_jni_surface_destroyed(JNIEnv* env, jobject thiz) {
    (void)env;
    (void)thiz;
    pthread_mutex_lock(&g_surface_mutex);
    if (g_window) {
        ANativeWindow_release(g_window);
        g_window = NULL;
    }
    g_surface_dirty = true;
    pthread_mutex_unlock(&g_surface_mutex);
    LOGI("Surface destroyed");
}

void port_android_jni_on_touch(JNIEnv* env, jobject thiz, jint pointer_count, jfloatArray xs_arr, jfloatArray ys_arr) {
    (void)thiz;
    float xs[8];
    float ys[8];
    jint n = pointer_count;
    if (n < 0) n = 0;
    if (n > 8) n = 8;
    if (n > 0) {
        (*env)->GetFloatArrayRegion(env, xs_arr, 0, n, xs);
        (*env)->GetFloatArrayRegion(env, ys_arr, 0, n, ys);
    }

    pthread_mutex_lock(&g_surface_mutex);
    float w = (float)((g_win_w > 0) ? g_win_w : 2400);
    pthread_mutex_unlock(&g_surface_mutex);

    bool left = false;
    bool right = false;
    bool space = false;
    bool center_touch = false;
    int32_t cx = 0;
    int32_t cy = 0;

    for (jint i = 0; i < n; i++) {
        float x = xs[i];
        float y = ys[i];
        if (x < w * 0.11f) {
            left = true;
        } else if (x < w * 0.22f) {
            right = true;
        } else if (x > w * 0.78f) {
            space = true;
        } else if (!center_touch) {
            center_touch = true;
            cx = (int32_t)x;
            cy = (int32_t)y;
        }
    }

    pthread_mutex_lock(&g_input_mutex);
    g_key_count = 0;
    if (left) g_keys[g_key_count++] = PYXEL_KEY_LEFT;
    if (right) g_keys[g_key_count++] = PYXEL_KEY_RIGHT;
    if (space) g_keys[g_key_count++] = PYXEL_KEY_SPACE;
    g_touch.pressed = center_touch;
    if (center_touch) {
        g_touch.x = cx;
        g_touch.y = cy;
    }
    pthread_mutex_unlock(&g_input_mutex);
}

void port_android_jni_start_game(JNIEnv* env, jobject thiz) {
    (void)env;
    (void)thiz;
    pthread_mutex_lock(&g_thread_mutex);
    if (!g_game_running) {
        g_game_running = true;
        g_frames_presented = 0;
        g_audio_callbacks = 0;
        g_audio_nonzero_callbacks = 0;
        g_first_frame_logged = false;
        if (pthread_create(&g_game_thread, NULL, game_thread_entry, NULL) != 0) {
            LOGE("pthread_create failed");
            g_game_running = false;
        }
    }
    pthread_mutex_unlock(&g_thread_mutex);
}

void port_android_jni_pause_game(JNIEnv* env, jobject thiz) {
    (void)env;
    (void)thiz;
    pyxel_port_audio_pause(true);
}

void port_android_jni_resume_game(JNIEnv* env, jobject thiz) {
    (void)env;
    (void)thiz;
    if (g_audio_stream != NULL) {
        pyxel_port_audio_pause(false);
    }
}

void port_android_jni_stop_game(JNIEnv* env, jobject thiz) {
    (void)env;
    (void)thiz;
    pthread_mutex_lock(&g_thread_mutex);
    if (g_game_running) {
        pyxel_android_request_quit();
        pthread_t t = g_game_thread;
        g_game_running = false;
        pthread_mutex_unlock(&g_thread_mutex);
        pthread_join(t, NULL);
        return;
    }
    pthread_mutex_unlock(&g_thread_mutex);
}
