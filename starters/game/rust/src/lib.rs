//! %NAME%: a small game: tap the dot before it jumps away. 20 jumps, a little faster each time.
//! It draws the screen itself (`Event::Redraw`) and moves by a timer (`Event::Timer`).
#![no_std]

extern crate alloc;

use alloc::format;
use pda::{App, Color, Event, Font, SCREEN_H, SCREEN_W};

const JUMPS: u32 = 20;
const RADIUS: i32 = 14;
/// Below the title and the score.
const TOP: i32 = 40;

struct MyApp {
    x: i32,
    y: i32,
    /// So far; the game is on from 1 to `JUMPS`.
    jumps: u32,
    caught: u32,
    /// This dot is caught already.
    hit: bool,
    seed: u32,
}

fn middle(line: i32, text: &str, font: Font) {
    pda::text(font, (SCREEN_W - pda::text_width(font, text)) / 2, line, text, Color::TEXT);
}

impl MyApp {
    /// A number from `lo` to `hi`.
    fn random(&mut self, lo: i32, hi: i32) -> i32 {
        self.seed = self.seed.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
        lo + ((self.seed >> 8) % (hi - lo + 1) as u32) as i32
    }

    fn playing(&self) -> bool {
        (1..=JUMPS).contains(&self.jumps)
    }

    fn draw(&self) {
        pda::fill_rect(0, 20, SCREEN_W, SCREEN_H - 20, Color::BG);
        if self.playing() {
            pda::text(Font::Std, 4, 22, &format!("Caught: {}", self.caught), Color::TEXT);
            let radius = if self.hit { RADIUS / 3 } else { RADIUS };
            pda::fill_circle(self.x, self.y, radius, Color::ACCENT);
            return;
        }
        if self.jumps > 0 {
            middle(90, &format!("{} of {}", self.caught, JUMPS), Font::Large);
        }
        middle(120, "Tap the dot before it jumps.", Font::Std);
        middle(140, "Tap to start.", Font::Bold);
    }

    fn jump(&mut self) {
        self.jumps += 1;
        self.hit = false;
        if self.playing() {
            self.x = self.random(RADIUS, SCREEN_W - RADIUS - 1);
            self.y = self.random(TOP + RADIUS, SCREEN_H - RADIUS - 1);
            pda::set_timer(Some(1000 - 25 * self.jumps));
        }
        self.draw();
    }

    fn pen_down(&mut self, px: i32, py: i32) {
        let (dx, dy) = (px - self.x, py - self.y);
        if !self.playing() {
            self.jumps = 0;
            self.caught = 0;
            self.jump();
        } else if !self.hit && dx * dx + dy * dy <= (RADIUS + 4) * (RADIUS + 4) {
            self.hit = true;
            self.caught += 1;
            pda::beep(1500, 30);
            self.draw();
        }
    }
}

impl App for MyApp {
    fn start() -> Self {
        pda::title("%NAME%");
        MyApp { x: 0, y: 0, jumps: 0, caught: 0, hit: false, seed: 0 }
    }

    fn event(&mut self, e: &Event) {
        match *e {
            Event::Redraw => self.draw(),
            Event::Timer => self.jump(),
            Event::PenDown { x, y } => {
                // when the pen comes down is the chance in the game
                self.seed = self.seed.wrapping_add(pda::time::millis());
                self.pen_down(x, y);
            }
            _ => {}
        }
    }
}

pda::app!(MyApp);
