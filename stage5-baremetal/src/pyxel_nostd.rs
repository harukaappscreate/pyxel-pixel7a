//! Small bare-metal `#![no_std]` drawing module in the style of Pyxel v3.0.8 (not the Pyxel engine).
//!
//! Palette (`DEFAULT_COLORS`) and 4x6 bitmap font (`FONT_DATA`) are verbatim
//! from `kitao/pyxel` v3.0.8 (`third_party/pyxel-core/src/settings.rs`, MIT License,
//! Copyright (c) 2018-2026 Takashi Kitao).

pub const SCREEN_W: usize = 160;
pub const SCREEN_H: usize = 120;

pub const DEFAULT_COLORS: [u32; 16] = [
    0x000000, 0x2b335f, 0x7e2072, 0x19959c, 0x8b4852, 0x395c98, 0xa9c1ff, 0xeeeeee,
    0xd4186c, 0xd38441, 0xe9c35b, 0x70c6a9, 0x7696de, 0xa3a3a3, 0xff9798, 0xedc7b0,
];

pub const FONT_WIDTH: usize = 4;
pub const FONT_HEIGHT: usize = 6;
pub const FONT_DATA: [u32; 96] = [
    0x000000, 0x444040, 0xaa0000, 0xaeaea0, 0x6c6c40, 0x824820, 0x4a4ac0, 0x440000, 0x244420,
    0x844480, 0xa4e4a0, 0x04e400, 0x000480, 0x00e000, 0x000040, 0x224880, 0x6aaac0, 0x4c4440,
    0xc248e0, 0xc242c0, 0xaae220, 0xe8c2c0, 0x68eae0, 0xe24880, 0xeaeae0, 0xeae2c0, 0x040400,
    0x040480, 0x248420, 0x0e0e00, 0x842480, 0xe24040, 0x4aa860, 0x4aeaa0, 0xcacac0, 0x688860,
    0xcaaac0, 0xe8e8e0, 0xe8e880, 0x68ea60, 0xaaeaa0, 0xe444e0, 0x222a40, 0xaacaa0, 0x8888e0,
    0xaeeaa0, 0xcaaaa0, 0x4aaa40, 0xcac880, 0x4aae60, 0xcaeca0, 0x6842c0, 0xe44440, 0xaaaa60,
    0xaaaa40, 0xaaeea0, 0xaa4aa0, 0xaa4440, 0xe248e0, 0x644460, 0x884220, 0xc444c0, 0x4a0000,
    0x0000e0, 0x840000, 0x06aa60, 0x8caac0, 0x068860, 0x26aa60, 0x06ac60, 0x24e440, 0x06ae24,
    0x8caaa0, 0x404440, 0x2022a4, 0x8acca0, 0xc444e0, 0x0eeea0, 0x0caaa0, 0x04aa40, 0x0caac8,
    0x06aa62, 0x068880, 0x06c6c0, 0x4e4460, 0x0aaa60, 0x0aaa40, 0x0aaee0, 0x0a44a0, 0x0aa624,
    0x0e24e0, 0x64c460, 0x444440, 0xc464c0, 0x6c0000, 0xeeeee0,
];

pub fn build_argb_lut() -> [u32; 16] {
    let mut lut = [0u32; 16];
    let mut i = 0;
    while i < 16 {
        lut[i] = 0xFF00_0000 | DEFAULT_COLORS[i];
        i += 1;
    }
    lut
}

pub struct Screen {
    pub data: [u8; SCREEN_W * SCREEN_H],
}

impl Screen {
    pub const fn new() -> Self {
        Self {
            data: [0; SCREEN_W * SCREEN_H],
        }
    }

    #[inline]
    pub fn cls(&mut self, col: u8) {
        self.data.fill(col & 0x0f);
    }

    #[inline]
    pub fn pset(&mut self, x: i32, y: i32, col: u8) {
        if x >= 0 && y >= 0 && (x as usize) < SCREEN_W && (y as usize) < SCREEN_H {
            self.data[y as usize * SCREEN_W + x as usize] = col & 0x0f;
        }
    }

    pub fn rect(&mut self, x: i32, y: i32, w: i32, h: i32, col: u8) {
        let x0 = x.max(0);
        let y0 = y.max(0);
        let x1 = (x + w).min(SCREEN_W as i32);
        let y1 = (y + h).min(SCREEN_H as i32);
        let c = col & 0x0f;
        for py in y0..y1 {
            let row = py as usize * SCREEN_W;
            for px in x0..x1 {
                self.data[row + px as usize] = c;
            }
        }
    }

    pub fn rectb(&mut self, x: i32, y: i32, w: i32, h: i32, col: u8) {
        if w <= 0 || h <= 0 {
            return;
        }
        self.rect(x, y, w, 1, col);
        self.rect(x, y + h - 1, w, 1, col);
        self.rect(x, y, 1, h, col);
        self.rect(x + w - 1, y, 1, h, col);
    }

    pub fn elli(&mut self, x: i32, y: i32, w: i32, h: i32, col: u8) {
        if w <= 0 || h <= 0 {
            return;
        }
        let rx = w as f32 * 0.5;
        let ry = h as f32 * 0.5;
        let cx = x as f32 + rx - 0.5;
        let cy = y as f32 + ry - 0.5;
        for py in y.max(0)..(y + h).min(SCREEN_H as i32) {
            let dy = (py as f32 - cy) / ry;
            for px in x.max(0)..(x + w).min(SCREEN_W as i32) {
                let dx = (px as f32 - cx) / rx;
                if dx * dx + dy * dy <= 1.0 {
                    self.pset(px, py, col);
                }
            }
        }
    }

    pub fn tri(&mut self, x1: i32, y1: i32, x2: i32, y2: i32, x3: i32, y3: i32, col: u8) {
        let min_x = x1.min(x2).min(x3).max(0);
        let max_x = x1.max(x2).max(x3).min(SCREEN_W as i32 - 1);
        let min_y = y1.min(y2).min(y3).max(0);
        let max_y = y1.max(y2).max(y3).min(SCREEN_H as i32 - 1);
        let area = (x2 - x1) * (y3 - y1) - (y2 - y1) * (x3 - x1);
        if area == 0 {
            return;
        }
        let sign = if area > 0 { 1 } else { -1 };
        for py in min_y..=max_y {
            for px in min_x..=max_x {
                let e1 = ((x2 - x1) * (py - y1) - (y2 - y1) * (px - x1)) * sign;
                let e2 = ((x3 - x2) * (py - y2) - (y3 - y2) * (px - x2)) * sign;
                let e3 = ((x1 - x3) * (py - y3) - (y1 - y3) * (px - x3)) * sign;
                if e1 >= 0 && e2 >= 0 && e3 >= 0 {
                    self.pset(px, py, col);
                }
            }
        }
    }

    pub fn sprite8(&mut self, x: i32, y: i32, rows: &[&str; 8], flip_x: bool, colkey: u8) {
        for (ry, line) in rows.iter().enumerate() {
            let bytes = line.as_bytes();
            for rx in 0..8 {
                let sx = if flip_x { 7 - rx } else { rx };
                let ch = bytes[sx];
                let col = match ch {
                    b'0'..=b'9' => ch - b'0',
                    b'A'..=b'F' => ch - b'A' + 10,
                    b'a'..=b'f' => ch - b'a' + 10,
                    _ => continue,
                };
                if col != colkey {
                    self.pset(x + rx as i32, y + ry as i32, col);
                }
            }
        }
    }

    pub fn text(&mut self, mut x: i32, y: i32, s: &str, col: u8) {
        let start_x = x;
        for ch in s.chars() {
            if ch == '\n' {
                x = start_x;
                continue;
            }
            if (' '..='\x7f').contains(&ch) {
                let glyph = FONT_DATA[(ch as usize) - (' ' as usize)];
                let mut bit = 0x80_0000u32;
                for gy in 0..FONT_HEIGHT {
                    for gx in 0..FONT_WIDTH {
                        if (glyph & bit) != 0 {
                            self.pset(x + gx as i32, y + gy as i32, col);
                        }
                        bit >>= 1;
                    }
                }
            }
            x += FONT_WIDTH as i32;
        }
    }
}
