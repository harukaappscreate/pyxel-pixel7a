//! Minimal safe hardware access for Pixel 7a (lynx / Tensor G2 gs201).
//! Touches ONLY: watchdogs (stop), DECON0 TRIG_CON (display refresh),
//! framebuffer 0xfac00000 (write-only), ARM generic timer, and read-only GPIO keys.

use core::arch::asm;
use core::ptr::{read_volatile, write_volatile};

pub const WDT_CL0_WTCON: usize = 0x1006_0000;
pub const WDT_CL1_WTCON: usize = 0x1007_0000;

pub const DECON0_TRIG_CON: usize = 0x1c24_0030;
pub const DECON0_TRIG_ENABLE: u32 = 0x3061;

pub const FB_BASE: usize = 0xfac0_0000;
pub const FB_W: usize = 1080;
pub const FB_H: usize = 2400;
pub const FB_STRIDE_PX: usize = FB_W; // stride = 4320 bytes = 1080 u32s

// Verified from linux-omamobile gs201_pin_alive & gs101_pin_far_alive:
// pinctrl_gpio_alive (0x180d0000) + gpa10 (0xe0) + DAT (0x04) = 0x180d00e4
//   bit 0: Power (active low), bit 1: Vol Down (active low)
// pinctrl_far_alive  (0x180e0000) + gpa8  (0x40) + DAT (0x04) = 0x180e0044
//   bit 5: Vol Up (active low)
pub const GPA10_DAT: usize = 0x180d_00e4;
pub const GPA8_DAT: usize = 0x180e_0044;

#[inline(always)]
pub fn read32(addr: usize) -> u32 {
    unsafe { read_volatile(addr as *const u32) }
}

#[inline(always)]
pub fn write32(addr: usize, val: u32) {
    unsafe { write_volatile(addr as *mut u32, val) }
}

pub fn disable_watchdogs() {
    write32(WDT_CL0_WTCON, read32(WDT_CL0_WTCON) & !0x25);
    write32(WDT_CL1_WTCON, read32(WDT_CL1_WTCON) & !0x25);
}

pub fn enable_display_trigger() -> (u32, u32) {
    let before = read32(DECON0_TRIG_CON);
    write32(DECON0_TRIG_CON, DECON0_TRIG_ENABLE);
    let after = read32(DECON0_TRIG_CON);
    (before, after)
}

#[inline(always)]
pub fn timer_freq() -> u64 {
    let f: u64;
    unsafe { asm!("mrs {}, cntfrq_el0", out(reg) f, options(nomem, nostack)) };
    f
}

#[inline(always)]
pub fn timer_count() -> u64 {
    let c: u64;
    unsafe {
        asm!("isb", "mrs {}, cntpct_el0", out(reg) c, options(nomem, nostack));
    }
    c
}

#[inline]
pub fn ticks_ms() -> u32 {
    let f = timer_freq();
    if f == 0 {
        return 0;
    }
    ((timer_count() * 1000) / f) as u32
}

pub fn delay_ms(ms: u32) {
    let f = timer_freq();
    if f == 0 {
        return;
    }
    let start = timer_count();
    let target = start + (f * ms as u64) / 1000;
    while timer_count() < target {
        core::hint::spin_loop();
    }
}

#[derive(Clone, Copy, Default)]
pub struct Buttons {
    pub left: bool,
    pub right: bool,
    pub jump: bool,
}

#[inline]
pub fn read_buttons() -> Buttons {
    let gpa10 = read32(GPA10_DAT);
    let gpa8 = read32(GPA8_DAT);
    Buttons {
        left: (gpa10 & (1 << 1)) == 0,  // Vol Down (gpa10-1 active low)
        right: (gpa8 & (1 << 5)) == 0,  // Vol Up   (gpa8-5  active low)
        jump: (gpa10 & (1 << 0)) == 0,  // Power    (gpa10-0 active low)
    }
}

/// Fill entire 1080x2400 framebuffer with a solid ARGB color once at boot.
pub fn fb_clear(argb: u32) {
    let row = [argb; FB_W];
    let fb = FB_BASE as *mut u32;
    for y in 0..FB_H {
        unsafe {
            core::ptr::copy_nonoverlapping(row.as_ptr(), fb.add(y * FB_STRIDE_PX), FB_W);
        }
    }
    unsafe { asm!("dsb st", options(nostack)) };
}

/// Fast sequential Write-Combining blit of a 160x120 indexed Pyxel canvas
/// scaled 9x (1440x1080) and rotated 90 deg CCW into portrait FB rows 480..1920.
pub fn fb_present_pyxel(indices: &[u8; 160 * 120], lut: &[u32; 16]) {
    const PYX_W: usize = 160;
    const PYX_H: usize = 120;
    const SCALE: usize = 9;
    const PY_OFFSET: usize = 480; // (2400 - 160*9) / 2

    let mut row = [0u32; FB_W];
    let fb = FB_BASE as *mut u32;

    for sx in 0..PYX_W {
        // Build one complete 1080-pixel portrait row sequentially (cache-friendly!).
        // Rotation: px = 1079 - ly, so sy = 0..120 runs from right -> left in `row`.
        for sy in 0..PYX_H {
            let color = lut[(indices[sy * PYX_W + sx] & 0x0f) as usize];
            let px_start = (PYX_H - 1 - sy) * SCALE;
            for dx in 0..SCALE {
                row[px_start + dx] = color;
            }
        }
        // Write 9 identical portrait rows linearly into WC framebuffer.
        let py_base = PY_OFFSET + sx * SCALE;
        for dy in 0..SCALE {
            unsafe {
                core::ptr::copy_nonoverlapping(
                    row.as_ptr(),
                    fb.add((py_base + dy) * FB_STRIDE_PX),
                    FB_W,
                );
            }
        }
    }
    unsafe { asm!("dsb st", options(nostack)) };
}

/// Draw crisp side-bar control indicators (top/bottom of portrait FB) showing
/// which physical buttons are pressed (zero Linux/Android UI!).
pub fn fb_draw_sidebar_buttons(btns: Buttons, lut: &[u32; 16]) {
    let fb = FB_BASE as *mut u32;
    let on = lut[10]; // Pyxel yellow
    let off = lut[1]; // Pyxel navy
    let border = lut[6]; // Pyxel light blue

    // Bottom of landscape (px = 0..320) -> left/right bar bands in portrait y
    draw_fb_box(fb, 40, 24, 340, 190, if btns.left { on } else { off }, border);
    draw_fb_box(fb, 40, 234, 340, 190, if btns.right { on } else { off }, border);
    draw_fb_box(fb, 40, 1960, 340, 410, if btns.jump { on } else { off }, border);
    unsafe { asm!("dsb st", options(nostack)) };
}

fn draw_fb_box(
    fb: *mut u32,
    px: usize,
    py: usize,
    pw: usize,
    ph: usize,
    fill: u32,
    border: u32,
) {
    let mut row = [0u32; 400];
    for y in 0..ph {
        let is_edge = y < 5 || y + 5 >= ph;
        for x in 0..pw {
            let b = is_edge || x < 5 || x + 5 >= pw;
            row[x] = if b { border } else { fill };
        }
        unsafe {
            core::ptr::copy_nonoverlapping(row.as_ptr(), fb.add((py + y) * FB_STRIDE_PX + px), pw);
        }
    }
}

/// Red diagnostic banner on panic.
pub fn fb_panic_bar() {
    let red = 0xFFFF_1840u32;
    let row = [red; FB_W];
    let fb = FB_BASE as *mut u32;
    for y in 0..80 {
        unsafe {
            core::ptr::copy_nonoverlapping(row.as_ptr(), fb.add(y * FB_STRIDE_PX), FB_W);
        }
    }
    unsafe { asm!("dsb st", options(nostack)) };
}
