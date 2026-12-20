// Raw Linux platform backend implementing the `pyxel_port_*` C ABI for Stage 4.
// Uses /dev/fb0 (simpledrm) + /dev/input/event* (Goodix GT9895 touch & GPIO keys).
// No Android, no X11, no Wayland, no GPU required.

#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

// Key codes matching Pyxel v3.0.8 src/platform/key.rs
#define PYXEL_KEY_SPACE 0x20u
#define PYXEL_KEY_RIGHT 0x4000004Fu
#define PYXEL_KEY_LEFT  0x40000050u

#define MAX_EVDEV 16
#define MAX_SLOTS 10

typedef struct {
    bool pressed;
    int32_t x;
    int32_t y;
} PortTouch;

typedef struct {
    int fd;
    bool is_touch;
    int32_t abs_x_max;
    int32_t abs_y_max;
    int32_t cur_slot;
    int32_t slot_id[MAX_SLOTS];
    int32_t slot_x[MAX_SLOTS];
    int32_t slot_y[MAX_SLOTS];
    bool btn_touch;
    int32_t single_x;
    int32_t single_y;
    bool key_vol_down;
    bool key_vol_up;
    bool key_power;
} EvdevState;

static uint64_t g_start_ns = 0;

// Framebuffer state (portrait hardware, logical landscape presentation)
static int g_fb_fd = -1;
static uint8_t* g_fb_map = NULL;
static uint8_t* g_fb_shadow = NULL;
static size_t g_fb_size = 0;
static uint32_t g_fb_w = 1080;
static uint32_t g_fb_h = 2400;
static uint32_t g_fb_stride = 1080 * 4;
static uint32_t g_fb_bpp = 32;
static uint32_t g_r_off = 16;
static uint32_t g_g_off = 8;
static uint32_t g_b_off = 0;
static bool g_fb_ready = false;
static bool g_first_frame = false;

static EvdevState g_evs[MAX_EVDEV];
static uint32_t g_last_rescan_ms = 0;
static bool g_audio_warned = false;
static uint32_t g_last_input_flags = 0;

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
    if (ms == 0) return;
    struct timespec req;
    req.tv_sec = ms / 1000u;
    req.tv_nsec = (long)(ms % 1000u) * 1000000L;
    nanosleep(&req, NULL);
}

static void init_fb(void) {
    if (g_fb_ready) return;
    g_fb_fd = open("/dev/fb0", O_RDWR);
    if (g_fb_fd < 0) {
        return;
    }
    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;
    if (ioctl(g_fb_fd, FBIOGET_VSCREENINFO, &vinfo) < 0 ||
        ioctl(g_fb_fd, FBIOGET_FSCREENINFO, &finfo) < 0) {
        fprintf(stderr, "pyxel-linux: fb ioctl failed: %s\n", strerror(errno));
        close(g_fb_fd);
        g_fb_fd = -1;
        return;
    }
    g_fb_w = vinfo.xres;
    g_fb_h = vinfo.yres;
    g_fb_stride = finfo.line_length;
    g_fb_bpp = vinfo.bits_per_pixel;
    g_r_off = vinfo.red.offset;
    g_g_off = vinfo.green.offset;
    g_b_off = vinfo.blue.offset;
    g_fb_size = (size_t)g_fb_stride * (size_t)g_fb_h;

    if (g_fb_bpp != 32) {
        fprintf(stderr, "pyxel-linux: unsupported fb bpp=%u\n", g_fb_bpp);
        close(g_fb_fd);
        g_fb_fd = -1;
        return;
    }

    g_fb_map = (uint8_t*)mmap(NULL, g_fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, g_fb_fd, 0);
    if (g_fb_map == MAP_FAILED) {
        fprintf(stderr, "pyxel-linux: fb mmap failed: %s\n", strerror(errno));
        g_fb_map = NULL;
        close(g_fb_fd);
        g_fb_fd = -1;
        return;
    }
    g_fb_shadow = (uint8_t*)calloc(1, g_fb_size);
    if (!g_fb_shadow) {
        munmap(g_fb_map, g_fb_size);
        g_fb_map = NULL;
        close(g_fb_fd);
        g_fb_fd = -1;
        return;
    }
    g_fb_ready = true;
    fprintf(stderr, "pyxel-linux: /dev/fb0 ready %ux%u bpp=%u stride=%u rgb_off=%u/%u/%u\n",
            g_fb_w, g_fb_h, g_fb_bpp, g_fb_stride, g_r_off, g_g_off, g_b_off);
}

static inline uint32_t pack_rgb(uint32_t rgb24) {
    uint32_t r = (rgb24 >> 16) & 0xFFu;
    uint32_t g = (rgb24 >> 8) & 0xFFu;
    uint32_t b = rgb24 & 0xFFu;
    return (0xFFu << 24) | (r << g_r_off) | (g << g_g_off) | (b << g_b_off);
}

static inline void put_landscape_px(uint32_t lx, uint32_t ly, uint32_t color) {
    // Rotate 90 deg CCW (USB-C on right): px = (fb_w - 1) - ly, py = lx
    if (lx >= g_fb_h || ly >= g_fb_w) return;
    uint32_t px = (g_fb_w - 1u) - ly;
    uint32_t py = lx;
    uint32_t* row = (uint32_t*)(g_fb_shadow + (size_t)py * g_fb_stride);
    row[px] = color;
}

static void draw_rect_l(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) {
    for (int32_t j = 0; j < h; j++) {
        for (int32_t i = 0; i < w; i++) {
            put_landscape_px((uint32_t)(x + i), (uint32_t)(y + j), color);
        }
    }
}

static void draw_rect_border_l(int32_t x, int32_t y, int32_t w, int32_t h, int32_t t, uint32_t color) {
    draw_rect_l(x, y, w, t, color);
    draw_rect_l(x, y + h - t, w, t, color);
    draw_rect_l(x, y, t, h, color);
    draw_rect_l(x + w - t, y, t, h, color);
}

static void draw_touch_chrome(void) {
    uint32_t lw = g_fb_h; // 2400
    uint32_t lh = g_fb_w; // 1080
    uint32_t bg_btn = pack_rgb(0x1D2238);
    uint32_t border = pack_rgb(0xA9C1FF);
    uint32_t accent = pack_rgb(0xE9C35B);
    uint32_t top = (int32_t)(lh * 0.56f);
    uint32_t bh = (int32_t)(lh * 0.36f);

    // Left button (<)
    draw_rect_l(24, top, 200, bh, bg_btn);
    draw_rect_border_l(24, top, 200, bh, 4, border);
    // Simple left chevron
    int32_t cy = top + bh / 2;
    for (int32_t d = 0; d < 28; d++) {
        draw_rect_l(100 + d, cy - d, 8, 8, accent);
        draw_rect_l(100 + d, cy + d, 8, 8, accent);
    }

    // Right button (>)
    draw_rect_l(240, top, 200, bh, bg_btn);
    draw_rect_border_l(240, top, 200, bh, 4, border);
    for (int32_t d = 0; d < 28; d++) {
        draw_rect_l(364 - d, cy - d, 8, 8, accent);
        draw_rect_l(364 - d, cy + d, 8, 8, accent);
    }

    // Jump button (right sidebar)
    int32_t jx = (int32_t)lw - 420;
    draw_rect_l(jx, top, 396, bh, bg_btn);
    draw_rect_border_l(jx, top, 396, bh, 4, border);
    // Up chevron for jump
    int32_t jcx = jx + 198;
    for (int32_t d = 0; d < 36; d++) {
        draw_rect_l(jcx - d, cy - 18 + d, 10, 10, accent);
        draw_rect_l(jcx + d, cy - 18 + d, 10, 10, accent);
    }
}

void pyxel_port_display_size(uint32_t* width, uint32_t* height) {
    init_fb();
    // Logical landscape dimensions (2400x1080 on Pixel 7a)
    *width = g_fb_h;
    *height = g_fb_w;
}

void pyxel_port_set_title(const char* title) {
    if (title) {
        fprintf(stderr, "pyxel-linux: title=%s\n", title);
    }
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
    init_fb();
    if (!g_fb_ready) return;

    uint32_t lut[256];
    memset(lut, 0, sizeof(lut));
    uint32_t n = num_colors < 256u ? num_colors : 256u;
    for (uint32_t i = 0; i < n; i++) {
        lut[i] = pack_rgb(palette[i]);
    }

    uint32_t bg = pack_rgb(0x0D0D14);
    uint32_t* s32 = (uint32_t*)g_fb_shadow;
    size_t total_words = g_fb_size / 4;
    for (size_t i = 0; i < total_words; i++) {
        s32[i] = bg;
    }

    draw_touch_chrome();

    int32_t scale = (int32_t)(screen_scale + 0.5f);
    if (scale < 1) scale = 1;
    int32_t draw_w = (int32_t)width * scale;
    int32_t draw_h = (int32_t)height * scale;
    int32_t ox = screen_x;
    int32_t oy = screen_y;
    if (draw_w > (int32_t)g_fb_h || draw_h > (int32_t)g_fb_w) {
        scale = (int32_t)((g_fb_h / width < g_fb_w / height) ? (g_fb_h / width) : (g_fb_w / height));
        if (scale < 1) scale = 1;
        draw_w = (int32_t)width * scale;
        draw_h = (int32_t)height * scale;
        ox = ((int32_t)g_fb_h - draw_w) / 2;
        oy = ((int32_t)g_fb_w - draw_h) / 2;
    }

    for (uint32_t y = 0; y < height; y++) {
        const uint8_t* src = indices + (size_t)y * width;
        int32_t ly_base = oy + (int32_t)y * scale;
        for (uint32_t x = 0; x < width; x++) {
            uint32_t col = lut[src[x]];
            int32_t lx_base = ox + (int32_t)x * scale;
            for (int32_t dy = 0; dy < scale; dy++) {
                uint32_t ly = (uint32_t)(ly_base + dy);
                if (ly >= g_fb_w) continue;
                uint32_t px = (g_fb_w - 1u) - ly;
                for (int32_t dx = 0; dx < scale; dx++) {
                    uint32_t py = (uint32_t)(lx_base + dx);
                    if (py >= g_fb_h) continue;
                    ((uint32_t*)(g_fb_shadow + (size_t)py * g_fb_stride))[px] = col;
                }
            }
        }
    }

    memcpy(g_fb_map, g_fb_shadow, g_fb_size);

    if (!g_first_frame) {
        g_first_frame = true;
        fprintf(stderr, "pyxel-linux: first frame presented pyxel=%ux%u fb=%ux%u scale=%d pos=(%d,%d)\n",
                width, height, g_fb_w, g_fb_h, scale, ox, oy);
    }
}

// --- Input (/dev/input/event*) ---

static void evdev_open_slot(int i) {
    if (g_evs[i].fd >= 0) return;
    char path[32];
    snprintf(path, sizeof(path), "/dev/input/event%d", i);
    int fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) return;

    char name[128] = "unknown";
    ioctl(fd, EVIOCGNAME(sizeof(name)), name);

    struct input_absinfo ax, ay;
    bool is_touch = false;
    int32_t ax_max = (int32_t)g_fb_w;
    int32_t ay_max = (int32_t)g_fb_h;
    if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax) == 0 &&
        ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay) == 0 &&
        ax.maximum > 0 && ay.maximum > 0) {
        is_touch = true;
        ax_max = ax.maximum;
        ay_max = ay.maximum;
    } else if (ioctl(fd, EVIOCGABS(ABS_X), &ax) == 0 &&
               ioctl(fd, EVIOCGABS(ABS_Y), &ay) == 0 &&
               ax.maximum > 0 && ay.maximum > 0) {
        is_touch = true;
        ax_max = ax.maximum;
        ay_max = ay.maximum;
    }

    g_evs[i].fd = fd;
    g_evs[i].is_touch = is_touch;
    g_evs[i].abs_x_max = ax_max;
    g_evs[i].abs_y_max = ay_max;
    g_evs[i].cur_slot = 0;
    for (int s = 0; s < MAX_SLOTS; s++) g_evs[i].slot_id[s] = -1;
    fprintf(stderr, "pyxel-linux: opened %s (%s) touch=%d max=%dx%d\n",
            path, name, is_touch ? 1 : 0, ax_max, ay_max);
}

static void evdev_init_once(void) {
    static bool initialized = false;
    if (!initialized) {
        initialized = true;
        for (int i = 0; i < MAX_EVDEV; i++) {
            g_evs[i].fd = -1;
            for (int s = 0; s < MAX_SLOTS; s++) g_evs[i].slot_id[s] = -1;
        }
    }
    uint32_t now = pyxel_port_ticks_ms();
    if (g_last_rescan_ms == 0 || now - g_last_rescan_ms >= 2000u) {
        g_last_rescan_ms = now;
        for (int i = 0; i < MAX_EVDEV; i++) {
            evdev_open_slot(i);
        }
    }
}

static void evdev_poll(void) {
    evdev_init_once();
    struct input_event ev;
    for (int i = 0; i < MAX_EVDEV; i++) {
        EvdevState* st = &g_evs[i];
        if (st->fd < 0) continue;
        while (read(st->fd, &ev, sizeof(ev)) == (ssize_t)sizeof(ev)) {
            if (ev.type == EV_ABS) {
                switch (ev.code) {
                    case ABS_MT_SLOT:
                        if (ev.value >= 0 && ev.value < MAX_SLOTS) st->cur_slot = ev.value;
                        break;
                    case ABS_MT_TRACKING_ID:
                        st->slot_id[st->cur_slot] = ev.value;
                        break;
                    case ABS_MT_POSITION_X:
                        st->slot_x[st->cur_slot] = ev.value;
                        break;
                    case ABS_MT_POSITION_Y:
                        st->slot_y[st->cur_slot] = ev.value;
                        break;
                    case ABS_X:
                        st->single_x = ev.value;
                        break;
                    case ABS_Y:
                        st->single_y = ev.value;
                        break;
                    default:
                        break;
                }
            } else if (ev.type == EV_KEY) {
                bool down = (ev.value != 0);
                switch (ev.code) {
                    case BTN_TOUCH: st->btn_touch = down; break;
                    case KEY_VOLUMEDOWN: st->key_vol_down = down; break;
                    case KEY_VOLUMEUP: st->key_vol_up = down; break;
                    case KEY_POWER: st->key_power = down; break;
                    default: break;
                }
            }
        }
    }
}

static void map_touch_to_landscape(int32_t raw_x, int32_t raw_y, const EvdevState* st,
                                   int32_t* out_lx, int32_t* out_ly) {
    int32_t px = (int32_t)((int64_t)raw_x * (int64_t)(g_fb_w - 1) / (st->abs_x_max > 0 ? st->abs_x_max : 1));
    int32_t py = (int32_t)((int64_t)raw_y * (int64_t)(g_fb_h - 1) / (st->abs_y_max > 0 ? st->abs_y_max : 1));
    *out_lx = py;
    *out_ly = (int32_t)(g_fb_w - 1) - px;
}

bool pyxel_port_read_touch(PortTouch* touch) {
    evdev_poll();
    touch->pressed = false;
    touch->x = 0;
    touch->y = 0;
    float w = (float)g_fb_h;
    for (int i = 0; i < MAX_EVDEV; i++) {
        EvdevState* st = &g_evs[i];
        if (!st->is_touch || st->fd < 0) continue;
        for (int s = 0; s < MAX_SLOTS; s++) {
            if (st->slot_id[s] >= 0) {
                int32_t lx, ly;
                map_touch_to_landscape(st->slot_x[s], st->slot_y[s], st, &lx, &ly);
                if (lx >= w * 0.22f && lx <= w * 0.78f) {
                    touch->pressed = true;
                    touch->x = lx;
                    touch->y = ly;
                    return true;
                }
            }
        }
        if (st->btn_touch) {
            int32_t lx, ly;
            map_touch_to_landscape(st->single_x, st->single_y, st, &lx, &ly);
            if (lx >= w * 0.22f && lx <= w * 0.78f) {
                touch->pressed = true;
                touch->x = lx;
                touch->y = ly;
                return true;
            }
        }
    }
    return true;
}

uint32_t pyxel_port_read_keys(uint32_t* keys, uint32_t max_keys) {
    evdev_poll();
    bool left = false, right = false, space = false;
    float w = (float)g_fb_h;

    for (int i = 0; i < MAX_EVDEV; i++) {
        EvdevState* st = &g_evs[i];
        if (st->fd < 0) continue;
        if (st->key_vol_down) left = true;
        if (st->key_vol_up) right = true;
        if (st->key_power) space = true;
        if (!st->is_touch) continue;
        for (int s = 0; s < MAX_SLOTS; s++) {
            if (st->slot_id[s] >= 0) {
                int32_t lx, ly;
                map_touch_to_landscape(st->slot_x[s], st->slot_y[s], st, &lx, &ly);
                if (lx < w * 0.11f) left = true;
                else if (lx < w * 0.22f) right = true;
                else if (lx > w * 0.78f) space = true;
            }
        }
    }

    uint32_t flags = (left ? 1u : 0u) | (right ? 2u : 0u) | (space ? 4u : 0u);
    if (flags != g_last_input_flags) {
        g_last_input_flags = flags;
        if (flags) {
            fprintf(stderr, "pyxel-linux: input flags=0x%x (L=%d R=%d J=%d)\n", flags, left, right, space);
        }
    }

    uint32_t n = 0;
    if (left && n < max_keys) keys[n++] = PYXEL_KEY_LEFT;
    if (right && n < max_keys) keys[n++] = PYXEL_KEY_RIGHT;
    if (space && n < max_keys) keys[n++] = PYXEL_KEY_SPACE;
    return n;
}

// --- Audio (silent stub on Stage 4 mainline Linux: AoC unsupported on lynx) ---

bool pyxel_port_audio_start(uint32_t sample_rate, uint32_t buffer_size) {
    (void)sample_rate;
    (void)buffer_size;
    if (!g_audio_warned) {
        g_audio_warned = true;
        fprintf(stderr, "pyxel-linux: AoC speaker audio unsupported on lynx mainline; running silent\n");
    }
    return true;
}

void pyxel_port_audio_pause(bool paused) { (void)paused; }
void pyxel_port_audio_stop(void) {}
void pyxel_port_audio_lock(void) {}
void pyxel_port_audio_unlock(void) {}
