//! %NAME%: a platform game. Run and jump through the level (level.tmj, made in Studio's map editor),
//! pick up the gems and find the door. Three scenes, as an enum: the title, the level and the end.
//! The pictures are hero.tsj and tiles.tsj, drawn in Studio's sprite editor.
#![no_std]

extern crate alloc;

use alloc::format;
use alloc::string::String;
use pda::game::{self, Anim, Flip, GameBox, Map, Sheet, Sparks};
use pda::{App, Color, Event, Font, SCREEN_W};

/// Pixels a second (a second).
const RUN: i32 = 80;
const JUMP: i32 = -380;
const GRAVITY: i32 = 900;
const FALL: i32 = 300;

fn middle(y: i32, s: &str, font: Font) {
    pda::text(font, (SCREEN_W - pda::text_width(font, s)) / 2, y, s, Color::BLACK);
}

/// The level, while it is played.
struct Level {
    map: Map,
    walk: Anim,
    tile_w: i32,
    tile_h: i32,
    height: i32,
    /// The hero's box inside its frame (hero.tsj's collision box).
    frame_box: GameBox,
    p: GameBox,
    start: (i32, i32),
    vx: i32,
    vy: i32,
    /// Sub-pixels, in 1/1000 pixel.
    fx: i32,
    fy: i32,
    ground: bool,
    face: Flip,
    cam: (i32, i32),
    gems: i32,
    total: i32,
    clock: u32,
    time_ms: u32,
    started: bool,
    /// What the screen shows, to draw only when it changes.
    shown: String,
}

enum Scene {
    Title,
    Play(Level),
    Won { gems: i32, total: i32, secs: u32, place: Option<usize> },
}

struct Game {
    hero: Sheet,
    scene: Scene,
}

impl Level {
    fn new(hero: &Sheet) -> Level {
        let map = Map::load("pkg:level.tmj").expect("level.tmj");
        let info = map.info();
        let b = hero.frame_box(0);
        let s = map.objects(Some("player")).remove(0);
        let start = (s.x, s.y - b.h);
        let total = map.objects(Some("gem")).len() as i32;
        let p = GameBox::new(start.0, start.1, b.w, b.h);
        let cam = map.camera(p.x + p.w / 2, p.y + p.h / 2, (0, 0));
        Level {
            walk: hero.anim("walk").expect("walk"),
            tile_w: info.tile_w,
            tile_h: info.tile_h,
            height: info.h,
            frame_box: b,
            p,
            start,
            vx: 0,
            vy: 0,
            fx: 0,
            fy: 0,
            ground: false,
            face: Flip::NONE,
            cam,
            gems: 0,
            total,
            clock: 0,
            time_ms: 0,
            started: false,
            shown: String::new(),
            map,
        }
    }

    fn frame_now(&self, hero: &Sheet) -> u32 {
        if !self.ground {
            3
        } else if self.vx != 0 {
            hero.anim_frame(self.walk, self.clock, true)
        } else {
            0
        }
    }

    fn draw(&self, hero: &Sheet) {
        pda::clear(Color::WHITE);
        self.map.draw(game::Layers::Below, self.cam);
        let (fb, p, cam) = (self.frame_box, self.p, self.cam);
        hero.draw(self.frame_now(hero), p.x - fb.x - cam.0, p.y - fb.y - cam.1, self.face);
        game::draw_particles(cam);
        pda::fill_rect(0, 0, SCREEN_W, 12, Color::WHITE);
        pda::text(Font::Small, 2, 1, &format!("Gems: {} of {}", self.gems, self.total), Color::BLACK);
        let t = format!("{} s", self.time_ms / 1000);
        pda::text(Font::Small, SCREEN_W - pda::text_width(Font::Small, &t) - 2, 1, &t, Color::BLACK);
    }

    fn back_to_start(&mut self) {
        let p = self.p;
        let s = Sparks { speed: 80, life_ms: 400, gravity: 200, size: 2, color: Color::BLACK, ..Sparks::default() };
        game::particles(p.x + p.w / 2, p.y + p.h / 2, 16, &s);
        let _ = game::tune(2, "T200 O4 C16 <G16", false);
        (self.p.x, self.p.y) = self.start;
        (self.vx, self.vy, self.fx, self.fy) = (0, 0, 0, 0);
    }

    fn hurts(&self) -> bool {
        let (col, row) = ((self.p.x + self.p.w / 2).div_euclid(self.tile_w), (self.p.y + self.p.h - 1).div_euclid(self.tile_h));
        let t = self.map.tile(0, col, row);
        t != 0 && self.map.tile_int(t, "hurts") != 0
    }

    /// One frame; the end's numbers when the hero is out of the door.
    fn frame(&mut self, hero: &Sheet, dt: u32) -> Option<(i32, i32, u32)> {
        let pad = game::pad();
        let (mut left, mut right, mut jump) = (pad.left, pad.right, pad.a || pad.up);
        if let Some((px, py)) = game::pen() {
            if py < 80 {
                jump = true;
            } else if px < SCREEN_W / 3 {
                left = true;
            } else if px >= SCREEN_W * 2 / 3 {
                right = true;
            }
        }
        self.vx = right as i32 - left as i32;
        self.started = self.started || self.vx != 0 || jump;
        if self.started {
            self.time_ms += dt;
        }
        self.clock += dt;
        if self.vx != 0 {
            self.face = if self.vx < 0 { Flip::X } else { Flip::NONE };
        }
        if jump && self.ground {
            self.vy = JUMP;
            let _ = game::tune(1, "T200 O5 C16 G16", false);
        }
        let dt = dt as i32;
        self.vy = (self.vy + (GRAVITY * dt).div_euclid(1000)).min(FALL);
        self.fx += self.vx * RUN * dt;
        self.fy += self.vy * dt;
        let (dx, dy) = (self.fx.div_euclid(1000), self.fy.div_euclid(1000));
        self.fx -= dx * 1000;
        self.fy -= dy * 1000;
        let hit = self.map.move_box(&mut self.p, dx, dy);
        if hit.bottom || hit.top {
            self.vy = 0;
        }
        self.ground = hit.bottom;
        if self.hurts() || self.p.y > self.height {
            self.back_to_start();
        }
        for o in self.map.objects(Some("gem")) {
            if o.visible && self.p.overlaps(&GameBox::new(o.x, o.y, o.w, o.h)) {
                self.map.object_set(o.index, o.x, o.y, false);
                self.gems += 1;
                let s = Sparks { speed: 60, life_ms: 400, gravity: 120, size: 2, color: Color::BLACK, ..Sparks::default() };
                game::particles(o.x + 8, o.y + 8, 12, &s);
                let _ = game::tune(2, "T240 O6 E32 A32", false);
            }
        }
        let door = self.map.objects(Some("door")).remove(0);
        if self.p.overlaps(&GameBox::new(door.x, door.y, door.w, door.h)) {
            return Some((self.gems, self.total, self.time_ms / 1000));
        }
        let sparks = game::step_particles(dt as u32);
        let p = self.p;
        self.cam = self.map.camera(p.x + p.w / 2, p.y + p.h / 2, self.cam);
        let face = if self.face == Flip::X { "x" } else { "" };
        let now = format!("{},{},{},{},{},{},{},{}", p.x, p.y, self.cam.0, self.cam.1, self.frame_now(hero), face,
                          self.gems, self.time_ms / 1000);
        if now != self.shown || sparks > 0 {
            // the screen changes only when something on it does
            self.shown = now;
            self.draw(hero);
        }
        None
    }
}

impl Game {
    fn go(&mut self, scene: Scene) {
        if let Scene::Play(_) = self.scene {
            game::clear_particles();
        }
        self.scene = scene;
        let _ = game::frames(match self.scene {
            Scene::Play(_) => 30,
            _ => 10, // to see A pressed
        });
        if let Scene::Won { place, .. } = self.scene {
            let _ = place;
            let _ = game::tune(1, "T160 O5 C8 E8 G8 >C4", false);
        }
        self.draw();
    }

    fn play(&mut self) {
        let level = Level::new(&self.hero);
        self.go(Scene::Play(level));
    }

    fn draw(&self) {
        match &self.scene {
            Scene::Title => {
                pda::clear(Color::WHITE);
                middle(50, "%NAME%", Font::Large);
                self.hero.draw(0, SCREEN_W / 2 - 8, 90, Flip::NONE);
                match game::scores("time").first() {
                    Some(best) => middle(130, &format!("Best time: {} s", best.score), Font::Std),
                    None => middle(130, "Pick up the gems, find the door.", Font::Std),
                }
                middle(170, "Tap or press A to start", Font::Bold);
            }
            Scene::Play(level) => level.draw(&self.hero),
            Scene::Won { gems, total, secs, place } => {
                pda::clear(Color::WHITE);
                middle(50, &format!("Out in {} s", secs), Font::Large);
                middle(90, &format!("Gems: {} of {}", gems, total), Font::Std);
                match place {
                    Some(0) => middle(110, "Your best time!", Font::Bold),
                    Some(n) => middle(110, &format!("Number {} of your times", n + 1), Font::Std),
                    None => {}
                }
                middle(170, "Tap or press A to play again", Font::Bold);
            }
        }
    }

    fn frame(&mut self, dt: u32) {
        let won = match &mut self.scene {
            Scene::Play(level) => level.frame(&self.hero, dt),
            _ => {
                if game::pad().a {
                    self.play();
                }
                return;
            }
        };
        if let Some((gems, total, secs)) = won {
            let place = game::add_score("time", "You", secs as i32, true); // fewer seconds are better
            self.go(Scene::Won { gems, total, secs, place });
        }
    }
}

impl App for Game {
    fn start() -> Self {
        let hero = Sheet::load("pkg:hero.tsj", 0, 0).expect("hero.tsj");
        let g = Game { hero, scene: Scene::Title };
        let _ = game::frames(10);
        g
    }

    fn event(&mut self, e: &Event) {
        match *e {
            Event::Redraw => self.draw(),
            Event::Frame { dt, .. } => self.frame(dt),
            Event::PenDown { .. } if !matches!(self.scene, Scene::Play(_)) => self.play(),
            _ => {}
        }
    }
}

pda::app!(Game);
