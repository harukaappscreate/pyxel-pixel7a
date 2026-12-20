// Generic C-ABI platform backend for Pyxel v3.0.8 (modeled after pyxel-tab5's platform/esp.rs).
//
// Not part of upstream Pyxel. Replaces SDL2 with a minimal `pyxel_port_*` C ABI
// so the same core can run on Android NDK (Stage 2), Linux (Stage 4), and bare metal (Stage 5).

use std::cell::{Cell, RefCell};
use std::ffi::{c_char, CString};
use std::sync::atomic::{AtomicBool, Ordering};

use glow::Context;

use super::event::Event;
use super::facade::GlProfile;
use super::key::{Key, MOUSE_BUTTON_LEFT, MOUSE_POS_X, MOUSE_POS_Y};

#[repr(C)]
pub struct PortTouch {
    pub pressed: bool,
    pub x: i32,
    pub y: i32,
}

extern "C" {
    fn pyxel_port_ticks_ms() -> u32;
    fn pyxel_port_delay_ms(ms: u32);
    fn pyxel_port_display_size(width: *mut u32, height: *mut u32);
    fn pyxel_port_set_title(title: *const c_char);
    fn pyxel_port_present(
        indices: *const u8,
        width: u32,
        height: u32,
        palette: *const u32,
        num_colors: u32,
        screen_x: i32,
        screen_y: i32,
        screen_scale: f32,
    );
    fn pyxel_port_read_touch(touch: *mut PortTouch) -> bool;
    fn pyxel_port_read_keys(keys: *mut u32, max: u32) -> u32;
    fn pyxel_port_audio_start(sample_rate: u32, buffer_size: u32) -> bool;
    fn pyxel_port_audio_pause(paused: bool);
    fn pyxel_port_audio_stop();
    fn pyxel_port_audio_lock();
    fn pyxel_port_audio_unlock();
}

struct AudioSlot(RefCell<Option<Box<dyn FnMut(&mut [i16])>>>);
// SAFETY: accessed only while the port's audio mutex is held.
unsafe impl Sync for AudioSlot {}
static AUDIO_CALLBACK: AudioSlot = AudioSlot(RefCell::new(None));
static AUDIO_PAUSED: AtomicBool = AtomicBool::new(true);

/// Called by the platform audio callback/thread with the audio mutex held.
#[no_mangle]
pub extern "C" fn pyxel_port_audio_fill(buf: *mut i16, len: u32) {
    // SAFETY: caller provides a valid writable buffer of `len` samples.
    let buf = unsafe { std::slice::from_raw_parts_mut(buf, len as usize) };
    if AUDIO_PAUSED.load(Ordering::Relaxed) {
        buf.fill(0);
        return;
    }
    match AUDIO_CALLBACK.0.try_borrow_mut() {
        Ok(mut cb) => match cb.as_mut() {
            Some(cb) => cb(buf),
            None => buf.fill(0),
        },
        Err(_) => buf.fill(0),
    }
}

pub struct PlatformPort {
    display_size: (u32, u32),
    window_size: (u32, u32),
    pub mouse_pos: Option<(i32, i32)>,
    touch_down: Cell<bool>,
    last_pos: Cell<(i32, i32)>,
    next_frame_ms: f64,
    held_keys: Vec<Key>,
}

impl PlatformPort {
    pub fn new() -> Self {
        Self {
            display_size: (1280, 720),
            window_size: (1280, 720),
            mouse_pos: None,
            touch_down: Cell::new(false),
            last_pos: Cell::new((i32::MIN, i32::MIN)),
            next_frame_ms: 0.0,
            held_keys: Vec::new(),
        }
    }

    fn refresh_display_size(&self) -> (u32, u32) {
        let (mut w, mut h) = (0u32, 0u32);
        unsafe { pyxel_port_display_size(&mut w, &mut h) };
        if w > 0 && h > 0 {
            (w, h)
        } else {
            self.display_size
        }
    }

    // Lifecycle

    pub fn init(&mut self, _headless: bool) {
        QUIT_REQUESTED.store(false, Ordering::Relaxed);
        let size = self.refresh_display_size();
        self.display_size = size;
        self.window_size = size;
    }

    pub fn quit(&mut self) {
        self.close_audio();
        request_quit();
    }

    pub fn ticks(&self) -> u32 {
        unsafe { pyxel_port_ticks_ms() }
    }

    pub fn export_browser_file(&self, _filename: &str) {}

    // Window

    pub fn init_window(&mut self, title: &str, _width: u32, _height: u32) {
        let size = self.refresh_display_size();
        self.display_size = size;
        self.window_size = size;
        self.set_window_title(title);
    }

    pub fn window_pos(&self) -> (i32, i32) {
        (0, 0)
    }

    pub fn set_window_pos(&mut self, _x: i32, _y: i32) {}

    pub fn window_size(&self) -> (u32, u32) {
        self.refresh_display_size()
    }

    pub fn set_window_size(&mut self, _width: u32, _height: u32) {}

    pub fn set_window_title(&mut self, title: &str) {
        if let Ok(title) = CString::new(title) {
            unsafe { pyxel_port_set_title(title.as_ptr()) };
        }
    }

    pub fn set_window_icon(&mut self, _width: u32, _height: u32, _rgba: &[u8]) {}

    pub fn is_fullscreen(&self) -> bool {
        true
    }

    pub fn set_fullscreen(&mut self, _enabled: bool) {}

    pub fn set_mouse_pos(&mut self, x: i32, y: i32) {
        self.mouse_pos = Some((x, y));
    }

    pub fn set_mouse_visible(&mut self, _visible: bool) {}

    pub fn display_size(&self) -> (u32, u32) {
        self.refresh_display_size()
    }

    // Audio

    pub fn start_audio<F: FnMut(&mut [i16]) + 'static>(
        &mut self,
        sample_rate: u32,
        buffer_size: u32,
        callback: F,
    ) {
        unsafe { pyxel_port_audio_lock() };
        *AUDIO_CALLBACK.0.borrow_mut() = Some(Box::new(callback));
        unsafe { pyxel_port_audio_unlock() };
        AUDIO_PAUSED.store(false, Ordering::Relaxed);
        if !unsafe { pyxel_port_audio_start(sample_rate, buffer_size) } {
            eprintln!("Failed to initialize audio device");
        }
    }

    pub fn close_audio(&mut self) {
        AUDIO_PAUSED.store(true, Ordering::Relaxed);
        unsafe { pyxel_port_audio_stop() };
        unsafe { pyxel_port_audio_lock() };
        *AUDIO_CALLBACK.0.borrow_mut() = None;
        unsafe { pyxel_port_audio_unlock() };
    }

    pub fn pause_audio(&mut self, paused: bool) {
        AUDIO_PAUSED.store(paused, Ordering::Relaxed);
        unsafe { pyxel_port_audio_pause(paused) };
    }

    pub fn lock_audio(&self) {
        unsafe { pyxel_port_audio_lock() };
    }

    pub fn unlock_audio(&self) {
        unsafe { pyxel_port_audio_unlock() };
    }

    // Frame loop

    pub fn run_frame_loop<F: FnMut(f32)>(fps: u32, mut callback: F) {
        let frame_ms = 1000.0 / fps.max(1) as f64;
        let mut last = unsafe { pyxel_port_ticks_ms() };
        let mut next = last as f64;
        loop {
            if QUIT_REQUESTED.swap(false, Ordering::Relaxed) {
                return;
            }
            let now = unsafe { pyxel_port_ticks_ms() };
            if (now as f64) < next {
                let wait = (next - now as f64).ceil() as u32;
                unsafe { pyxel_port_delay_ms(wait.min(16)) };
                continue;
            }
            let now = unsafe { pyxel_port_ticks_ms() };
            let delta = now.wrapping_sub(last) as f32;
            last = now;
            next += frame_ms;
            if (now as f64) > next + frame_ms * 4.0 {
                next = now as f64;
            }
            callback(delta);
            if QUIT_REQUESTED.swap(false, Ordering::Relaxed) {
                return;
            }
        }
    }

    pub fn step_frame(&mut self, fps: u32) {
        let frame_ms = 1000.0 / fps.max(1) as f64;
        let now = unsafe { pyxel_port_ticks_ms() } as f64;
        if self.next_frame_ms == 0.0 || now > self.next_frame_ms + frame_ms * 4.0 {
            self.next_frame_ms = now;
        }
        self.next_frame_ms += frame_ms;
        if now < self.next_frame_ms {
            unsafe { pyxel_port_delay_ms((self.next_frame_ms - now).ceil() as u32) };
        }
    }

    pub fn swap_window(&self) {}

    // Events

    pub fn poll_events(&mut self, pyxel_events: &mut Vec<Event>) {
        let mut buf = [0u32; 16];
        let n = unsafe { pyxel_port_read_keys(buf.as_mut_ptr(), buf.len() as u32) } as usize;
        let now = &buf[..n.min(buf.len())];
        for &key in now {
            if !self.held_keys.contains(&key) {
                pyxel_events.push(Event::KeyPressed { key });
            }
        }
        for &key in &self.held_keys {
            if !now.contains(&key) {
                pyxel_events.push(Event::KeyReleased { key });
            }
        }
        self.held_keys.clear();
        self.held_keys.extend_from_slice(now);

        let mut touch = PortTouch {
            pressed: false,
            x: 0,
            y: 0,
        };
        if !unsafe { pyxel_port_read_touch(&mut touch) } {
            return;
        }
        if touch.pressed {
            if self.last_pos.get() != (touch.x, touch.y) {
                self.last_pos.set((touch.x, touch.y));
                self.mouse_pos = Some((touch.x, touch.y));
                pyxel_events.push(Event::KeyValueChanged {
                    key: MOUSE_POS_X,
                    value: touch.x,
                });
                pyxel_events.push(Event::KeyValueChanged {
                    key: MOUSE_POS_Y,
                    value: touch.y,
                });
            }
            if !self.touch_down.get() {
                self.touch_down.set(true);
                pyxel_events.push(Event::KeyPressed {
                    key: MOUSE_BUTTON_LEFT,
                });
            }
        } else if self.touch_down.get() {
            self.touch_down.set(false);
            pyxel_events.push(Event::KeyReleased {
                key: MOUSE_BUTTON_LEFT,
            });
        }
    }

    // GL context is owned by the C/platform backend (EGL/GLES3 on Android, etc.).

    pub fn gl_profile(&self) -> GlProfile {
        GlProfile::None
    }

    pub fn with_gl_context<T>(&mut self, _f: impl FnOnce(&mut Context) -> T) -> T {
        panic!("GL context is managed by platform_port backend");
    }
}

static QUIT_REQUESTED: AtomicBool = AtomicBool::new(false);

pub fn request_quit() {
    QUIT_REQUESTED.store(true, Ordering::Relaxed);
}

pub fn present(
    indices: &[u8],
    width: u32,
    height: u32,
    palette: &[u32],
    screen_x: i32,
    screen_y: i32,
    screen_scale: f32,
) {
    unsafe {
        pyxel_port_present(
            indices.as_ptr(),
            width,
            height,
            palette.as_ptr(),
            palette.len() as u32,
            screen_x,
            screen_y,
            screen_scale,
        );
    }
}
