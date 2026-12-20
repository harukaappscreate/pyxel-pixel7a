//! Stage 4 raw Linux binary running the Jump & Coin game directly on
//! `/dev/fb0` (simpledrm) + `/dev/input/event*` using unmodified `third_party/pyxel-core` v3.0.8.

use pyxel::{Pyxel, PyxelCallback, KEY_LEFT, KEY_RIGHT, KEY_SPACE, MOUSE_BUTTON_LEFT};

const SCREEN_W: u32 = 160;
const SCREEN_H: u32 = 120;
const FPS: u32 = 30;

struct Platform {
    x: f32,
    y: f32,
    w: f32,
    vx: f32,
}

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
    score: u32,
    best: u32,
    game_over: bool,
    platforms: Vec<Platform>,
    coins: Vec<Coin>,
    clouds: [(f32, f32, f32); 5],
}

impl JumpGame {
    fn new() -> Self {
        let mut game = Self {
            player_x: 76.0,
            player_y: 80.0,
            player_vx: 0.0,
            player_vy: 0.0,
            facing: 1.0,
            on_ground: false,
            score: 0,
            best: 0,
            game_over: false,
            platforms: Vec::new(),
            coins: Vec::new(),
            clouds: [
                (16.0, 22.0, 0.20),
                (58.0, 14.0, 0.14),
                (108.0, 28.0, 0.24),
                (142.0, 18.0, 0.18),
                (82.0, 42.0, 0.12),
            ],
        };
        game.reset();
        game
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

        self.platforms = vec![
            Platform { x: 10.0, y: 102.0, w: 140.0, vx: 0.0 },
            Platform { x: 18.0, y: 78.0, w: 38.0, vx: 0.55 },
            Platform { x: 96.0, y: 66.0, w: 40.0, vx: -0.60 },
            Platform { x: 48.0, y: 46.0, w: 36.0, vx: 0.70 },
        ];
        self.coins = vec![
            Coin { x: 32.0, y: 66.0, active: true },
            Coin { x: 112.0, y: 54.0, active: true },
            Coin { x: 62.0, y: 34.0, active: true },
            Coin { x: 80.0, y: 88.0, active: true },
        ];
    }

    fn setup_assets() {
        let player_sprite = [
            "00888800",
            "08877880",
            "08707080",
            "08888880",
            "00555500",
            "055AA550",
            "00400400",
            "04400440",
        ];
        let coin_sprite = [
            "00AAAA00",
            "0A9779A0",
            "0A97A9A0",
            "0A97A9A0",
            "0A97A9A0",
            "0A9AA9A0",
            "00AAAA00",
            "00000000",
        ];
        let img = pyxel::images()[0].clone();
        let mut img = img.borrow_mut();
        let _ = img.set(0, 0, &player_sprite);
        let _ = img.set(8, 0, &coin_sprite);
    }

    fn respawn_coin(coin: &mut Coin, seed: u32) {
        coin.x = 14.0 + ((seed.wrapping_mul(37)) % 132) as f32;
        coin.y = 26.0 + ((seed.wrapping_mul(53)) % 68) as f32;
        coin.active = true;
    }
}

impl PyxelCallback for JumpGame {
    fn update(&mut self) {
        let frame = pyxel::frame_count();
        for c in &mut self.clouds {
            c.0 -= c.2;
            if c.0 < -28.0 {
                c.0 = SCREEN_W as f32 + 10.0;
            }
        }

        let jump_pressed = {
            let p = pyxel::pyxel();
            p.is_button_pressed(KEY_SPACE, None, None)
                || p.is_button_pressed(MOUSE_BUTTON_LEFT, None, None)
        };

        if self.game_over {
            if jump_pressed {
                self.reset();
            }
            return;
        }

        let (move_left, move_right) = {
            let p = pyxel::pyxel();
            (p.is_button_down(KEY_LEFT), p.is_button_down(KEY_RIGHT))
        };

        if move_left {
            self.player_vx = -2.1;
            self.facing = -1.0;
        } else if move_right {
            self.player_vx = 2.1;
            self.facing = 1.0;
        } else {
            self.player_vx *= 0.72;
            if self.player_vx.abs() < 0.08 {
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
                Self::respawn_coin(coin, frame + idx as u32 * 19 + self.score);
            }
        }
    }

    fn draw(&mut self) {
        let p = pyxel::pyxel();
        let frame = pyxel::frame_count();

        p.clear(12);
        for &(cx, cy, _) in &self.clouds {
            p.draw_ellipse(cx, cy, 24.0, 9.0, 7);
            p.draw_ellipse(cx + 8.0, cy - 3.0, 14.0, 7.0, 7);
        }
        for i in 0..5 {
            let hx = i as f32 * 42.0 - 12.0;
            p.draw_triangle(hx, 118.0, hx + 28.0, 76.0, hx + 56.0, 118.0, 5);
        }
        p.draw_rect(0.0, 112.0, SCREEN_W as f32, 8.0, 1);

        for plat in &self.platforms {
            p.draw_rect(plat.x, plat.y, plat.w, 6.0, 4);
            p.draw_rect(plat.x, plat.y, plat.w, 2.0, 11);
        }

        for (i, coin) in self.coins.iter().enumerate() {
            if coin.active {
                let bob = ((frame as f32 * 0.2 + i as f32).sin() * 2.0).round();
                p.draw_image(coin.x, coin.y + bob, 0, 8.0, 0.0, 8.0, 8.0, Some(0), None, None);
            }
        }

        let pw = if self.facing >= 0.0 { 8.0 } else { -8.0 };
        p.draw_image(self.player_x, self.player_y, 0, 0.0, 0.0, pw, 8.0, Some(0), None, None);

        // HUD
        p.draw_rect(0.0, 0.0, SCREEN_W as f32, 11.0, 1);
        let score_text = format!("S:{:04} B:{:04}", self.score, self.best);
        p.draw_text(4.0, 3.0, &score_text, 7, None);
        p.draw_text(86.0, 3.0, "PYXEL3.0.8 LINUX", 10, None);

        // Subtle bottom status bar
        p.draw_rect(0.0, 112.0, SCREEN_W as f32, 8.0, 1);
        p.draw_text(4.0, 113.0, "NO ANDROID / SIMPLEDRM FB0", 6, None);

        if self.game_over {
            p.draw_rect(34.0, 44.0, 92.0, 28.0, 0);
            p.draw_rect_border(34.0, 44.0, 92.0, 28.0, 10);
            p.draw_text(58.0, 50.0, "GAME OVER", 8, None);
            p.draw_text(44.0, 60.0, "TAP TO RESTART", 7, None);
        }
    }
}

fn main() {
    let _ = pyxel::init(
        SCREEN_W,
        SCREEN_H,
        Some("Pyxel 3.0.8 Linux Stage 4"),
        Some(FPS),
        None,
        None,
        None,
        None,
        Some(false),
    );
    JumpGame::setup_assets();
    Pyxel::run(JumpGame::new());
}
