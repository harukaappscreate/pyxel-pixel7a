#![no_std]
#![no_main]

mod hw;
mod pyxel_nostd;

use core::arch::global_asm;
use core::fmt::Write;
use core::panic::PanicInfo;

use libm::{fabsf, sinf};
use pyxel_nostd::{build_argb_lut, Screen, SCREEN_H, SCREEN_W};

global_asm!(include_str!("boot.S"));

#[panic_handler]
fn panic(_info: &PanicInfo) -> ! {
    hw::fb_panic_bar();
    loop {
        unsafe { core::arch::asm!("wfe") };
    }
}

const PLAYER_SPRITE: [&str; 8] = [
    "00888800",
    "08877880",
    "08707080",
    "08888880",
    "00555500",
    "055AA550",
    "00400400",
    "04400440",
];

const COIN_SPRITE: [&str; 8] = [
    "00AAAA00",
    "0A9779A0",
    "0A97A9A0",
    "0A97A9A0",
    "0A97A9A0",
    "0A9AA9A0",
    "00AAAA00",
    "00000000",
];

struct StackBuf<const N: usize> {
    buf: [u8; N],
    len: usize,
}

impl<const N: usize> StackBuf<N> {
    const fn new() -> Self {
        Self {
            buf: [0; N],
            len: 0,
        }
    }

    fn clear(&mut self) {
        self.len = 0;
    }

    fn as_str(&self) -> &str {
        core::str::from_utf8(&self.buf[..self.len]).unwrap_or("")
    }
}

impl<const N: usize> Write for StackBuf<N> {
    fn write_str(&mut self, s: &str) -> core::fmt::Result {
        for b in s.bytes() {
            if self.len >= N {
                break;
            }
            self.buf[self.len] = b;
            self.len += 1;
        }
        Ok(())
    }
}

#[derive(Clone, Copy)]
struct Platform {
    x: f32,
    y: f32,
    w: f32,
    vx: f32,
}

#[derive(Clone, Copy)]
struct Coin {
    x: f32,
    y: f32,
    active: bool,
}

struct JumpGame {
    player_x: f32,
    player_y: f32,
    player_vx: f32,
    player_vy: f32,
    facing: f32,
    on_ground: bool,
    prev_jump: bool,
    score: u32,
    best: u32,
    game_over: bool,
    platforms: [Platform; 4],
    coins: [Coin; 4],
    clouds: [(f32, f32, f32); 5],
}

impl JumpGame {
    fn new() -> Self {
        let mut g = Self {
            player_x: 76.0,
            player_y: 76.0,
            player_vx: 0.0,
            player_vy: -1.5,
            facing: 1.0,
            on_ground: false,
            prev_jump: false,
            score: 0,
            best: 0,
            game_over: false,
            platforms: [
                Platform { x: 10.0, y: 102.0, w: 140.0, vx: 0.0 },
                Platform { x: 18.0, y: 78.0, w: 38.0, vx: 0.55 },
                Platform { x: 96.0, y: 66.0, w: 40.0, vx: -0.60 },
                Platform { x: 48.0, y: 46.0, w: 36.0, vx: 0.70 },
            ],
            coins: [
                Coin { x: 32.0, y: 66.0, active: true },
                Coin { x: 112.0, y: 54.0, active: true },
                Coin { x: 62.0, y: 34.0, active: true },
                Coin { x: 80.0, y: 88.0, active: true },
            ],
            clouds: [
                (16.0, 22.0, 0.20),
                (58.0, 14.0, 0.14),
                (108.0, 28.0, 0.24),
                (142.0, 18.0, 0.18),
                (82.0, 42.0, 0.12),
            ],
        };
        g.reset();
        g
    }

    fn reset(&mut self) {
        self.player_x = 76.0;
        self.player_y = 76.0;
        self.player_vx = 0.0;
        self.player_vy = -1.5;
        self.facing = 1.0;
        self.on_ground = false;
        self.score = 0;
        self.game_over = false;
        self.platforms = [
            Platform { x: 10.0, y: 102.0, w: 140.0, vx: 0.0 },
            Platform { x: 18.0, y: 78.0, w: 38.0, vx: 0.55 },
            Platform { x: 96.0, y: 66.0, w: 40.0, vx: -0.60 },
            Platform { x: 48.0, y: 46.0, w: 36.0, vx: 0.70 },
        ];
        self.coins = [
            Coin { x: 32.0, y: 66.0, active: true },
            Coin { x: 112.0, y: 54.0, active: true },
            Coin { x: 62.0, y: 34.0, active: true },
            Coin { x: 80.0, y: 88.0, active: true },
        ];
    }

    fn update(&mut self, btns: hw::Buttons, frame: u32) {
        for c in &mut self.clouds {
            c.0 -= c.2;
            if c.0 < -28.0 {
                c.0 = SCREEN_W as f32 + 10.0;
            }
        }

        let jump_pressed = btns.jump && !self.prev_jump;
        self.prev_jump = btns.jump;

        if self.game_over {
            if jump_pressed {
                self.reset();
            }
            return;
        }

        if btns.left {
            self.player_vx = -2.1;
            self.facing = -1.0;
        } else if btns.right {
            self.player_vx = 2.1;
            self.facing = 1.0;
        } else {
            self.player_vx *= 0.72;
            if fabsf(self.player_vx) < 0.08 {
                self.player_vx = 0.0;
            }
        }

        if jump_pressed && self.on_ground {
            self.player_vy = -5.4;
            self.on_ground = false;
        } else if jump_pressed && self.player_vy > -1.0 && self.player_y > 20.0 {
            self.player_vy = -4.2;
        }

        for plat in &mut self.platforms {
            plat.x += plat.vx;
            if plat.x < 6.0 || plat.x + plat.w > SCREEN_W as f32 - 6.0 {
                plat.vx = -plat.vx;
            }
        }

        let prev_y = self.player_y;
        self.player_vy = (self.player_vy + 0.28).min(4.8);
        self.player_x = (self.player_x + self.player_vx).clamp(0.0, (SCREEN_W - 8) as f32);
        self.player_y += self.player_vy;

        self.on_ground = false;
        if self.player_vy >= 0.0 {
            for plat in &self.platforms {
                let hit_x = self.player_x + 7.0 > plat.x && self.player_x + 1.0 < plat.x + plat.w;
                let hit_y = prev_y + 8.0 <= plat.y + 3.0 && self.player_y + 8.0 >= plat.y;
                if hit_x && hit_y {
                    self.player_y = plat.y - 8.0;
                    self.player_vy = 0.0;
                    self.on_ground = true;
                    break;
                }
            }
        }

        if self.player_y > SCREEN_H as f32 + 4.0 {
            self.game_over = true;
            if self.score > self.best {
                self.best = self.score;
            }
            return;
        }

        for (idx, coin) in self.coins.iter_mut().enumerate() {
            if !coin.active {
                continue;
            }
            let dx = (self.player_x + 4.0) - (coin.x + 4.0);
            let dy = (self.player_y + 4.0) - (coin.y + 4.0);
            if dx * dx + dy * dy < 64.0 {
                self.score += 10;
                if self.score > self.best {
                    self.best = self.score;
                }
                let seed = frame.wrapping_add((idx as u32) * 19 + self.score);
                coin.x = 14.0 + (seed.wrapping_mul(37) % 132) as f32;
                coin.y = 26.0 + (seed.wrapping_mul(53) % 68) as f32;
                coin.active = true;
            }
        }
    }

    fn draw(&self, scr: &mut Screen, frame: u32, fps: u32, boot_el: u64, trig_after: u32, btns: hw::Buttons) {
        scr.cls(12);

        for &(cx, cy, _) in &self.clouds {
            scr.elli(cx as i32, cy as i32, 24, 9, 7);
            scr.elli(cx as i32 + 8, cy as i32 - 3, 14, 7, 7);
        }

        for i in 0..5 {
            let hx = i * 42 - 12;
            scr.tri(hx, 112, hx + 28, 76, hx + 56, 112, 5);
        }

        for plat in &self.platforms {
            scr.rect(plat.x as i32, plat.y as i32, plat.w as i32, 6, 4);
            scr.rect(plat.x as i32, plat.y as i32, plat.w as i32, 2, 11);
        }

        for (i, coin) in self.coins.iter().enumerate() {
            if coin.active {
                let bob = (sinf(frame as f32 * 0.2 + i as f32) * 2.0) as i32;
                scr.sprite8(coin.x as i32, coin.y as i32 + bob, &COIN_SPRITE, false, 0);
            }
        }

        scr.sprite8(
            self.player_x as i32,
            self.player_y as i32,
            &PLAYER_SPRITE,
            self.facing < 0.0,
            0,
        );

        let mut line = StackBuf::<48>::new();
        scr.rect(0, 0, SCREEN_W as i32, 10, 1);
        let _ = write!(line, "S:{:04} B:{:04}  PYXEL3.0.8 BARE", self.score, self.best);
        scr.text(3, 2, line.as_str(), 10);

        line.clear();
        scr.rect(0, 111, SCREEN_W as i32, 9, 1);
        let _ = write!(
            line,
            "NO OS EL{} T:{:04X} {:2}FPS {}{}{}",
            boot_el,
            trig_after,
            fps,
            if btns.left { 'L' } else { '.' },
            if btns.right { 'R' } else { '.' },
            if btns.jump { 'J' } else { '.' },
        );
        scr.text(3, 113, line.as_str(), 6);

        if self.game_over {
            scr.rect(34, 44, 92, 28, 0);
            scr.rectb(34, 44, 92, 28, 10);
            scr.text(58, 50, "GAME OVER", 8);
            scr.text(44, 60, "PWR TO RESTART", 7);
        }
    }
}

#[no_mangle]
pub extern "C" fn rust_main(_dtb_ptr: u64, boot_el: u64) -> ! {
    // Re-confirm watchdogs are disabled.
    hw::disable_watchdogs();

    // Enable DECON0 continuous scanout (same register verified in Stage 4!)
    let (_trig_before, trig_after) = hw::enable_display_trigger();

    let lut = build_argb_lut();
    hw::fb_clear(0xFF0D_0D14);

    let mut screen = Screen::new();
    let mut game = JumpGame::new();

    let mut frame: u32 = 0;
    let mut fps_frames: u32 = 0;
    let mut fps_start_ms = hw::ticks_ms();
    let mut fps: u32 = 0;
    let mut prev_btns = hw::Buttons::default();
    hw::fb_draw_sidebar_buttons(prev_btns, &lut);

    loop {
        let t0 = hw::ticks_ms();
        let btns = hw::read_buttons();

        if btns.left != prev_btns.left
            || btns.right != prev_btns.right
            || btns.jump != prev_btns.jump
        {
            hw::fb_draw_sidebar_buttons(btns, &lut);
            prev_btns = btns;
        }

        game.update(btns, frame);
        game.draw(&mut screen, frame, fps, boot_el, trig_after, btns);
        hw::fb_present_pyxel(&screen.data, &lut);

        frame = frame.wrapping_add(1);
        fps_frames += 1;
        let now = hw::ticks_ms();
        let elapsed = now.wrapping_sub(fps_start_ms);
        if elapsed >= 1000 {
            fps = fps_frames * 1000 / elapsed.max(1);
            fps_frames = 0;
            fps_start_ms = now;
        }

        // Target 30 FPS (33 ms frame period) to match Pyxel's default cadence cleanly.
        let spent = now.wrapping_sub(t0);
        if spent < 33 {
            hw::delay_ms(33 - spent);
        }
    }
}
