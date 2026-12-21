//! %NAME%: a top-down adventure. Walk the garden (world.tmj, made in Studio's map editor), find the
//! key, open the locked door and reach the chest behind it, keeping away from the slimes. Leaving
//! saves the game; the title offers to go on. Three scenes, as an enum: the title (with buttons),
//! the garden and the end. The pictures are tiles.tsj and people.tsj, from Studio's sprite editor.
#![no_std]

extern crate alloc;

use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;
use pda::ctl::{self, Kind, Rect};
use pda::game::{self, Anim, Flip, GameBox, Map, Sheet};
use pda::{App, Color, Event, Font, SCREEN_W};

const SPEED: i32 = 60; // pixels a second
const SLIME_SPEED: i32 = 26;
const NEAR: i32 = 8 * 16; // slimes wake this close
const NEW_GAME: u16 = 1;
const CONTINUE: u16 = 2;

fn middle(y: i32, s: &str, font: Font) {
    pda::text(font, (SCREEN_W - pda::text_width(font, s)) / 2, y, s, Color::BLACK);
}

fn centre(b: &GameBox) -> (i32, i32) {
    (b.x + b.w / 2, b.y + b.h / 2)
}

fn toward(d: i32, near: i32) -> i32 {
    if d > near {
        1
    } else if d < -near {
        -1
    } else {
        0
    }
}

/// Moves a box by sub-pixels (1/1000 pixel) kept in `f`.
fn glide(map: &Map, b: &mut GameBox, f: &mut (i32, i32), sx: i32, sy: i32, speed: i32, dt: i32) -> game::Hit {
    f.0 += sx * speed * dt;
    f.1 += sy * speed * dt;
    let (mx, my) = (f.0.div_euclid(1000), f.1.div_euclid(1000));
    f.0 -= mx * 1000;
    f.1 -= my * 1000;
    map.move_box(b, mx, my)
}

struct Slime {
    b: GameBox,
    f: (i32, i32),
    way: Vec<(i32, i32)>,
    think: i32,
}

#[derive(Clone, Copy, PartialEq)]
enum Face {
    Down = 0,
    Up = 1,
    Left = 2,
    Right = 3,
}

struct Garden {
    map: Map,
    tile_w: i32,
    tile_h: i32,
    ground: usize,
    walk: [Anim; 4],
    slime: Anim,
    p: GameBox,
    f: (i32, i32),
    face: Face,
    moving: bool,
    cam: (i32, i32),
    clock: u32,
    hearts: i32,
    has_key: bool,
    door_open: bool,
    hurt_until: u32,
    slimes: Vec<Slime>,
}

enum Scene {
    Title,
    Play(Garden),
    Finish(bool),
}

struct Game {
    people: Sheet,
    tiles: Sheet,
    scene: Scene,
}

impl Garden {
    fn new(people: &Sheet) -> Garden {
        let map = Map::load("pkg:world.tmj").expect("world.tmj");
        let info = map.info();
        let s = map.objects(Some("player")).remove(0);
        let slimes = map
            .objects(Some("slime"))
            .iter()
            .map(|o| Slime { b: GameBox::new(o.x + 2, o.y + 7, 12, 9), f: (0, 0), way: Vec::new(), think: 0 })
            .collect();
        let anim = |n: &str| people.anim(n).expect("an animation");
        let mut g = Garden {
            tile_w: info.tile_w,
            tile_h: info.tile_h,
            ground: map.layer("ground").unwrap_or(0),
            walk: [anim("down"), anim("up"), anim("left"), anim("right")],
            slime: anim("slime"),
            p: GameBox::new(s.x + 4, s.y + 8, 8, 8),
            f: (0, 0),
            face: Face::Down,
            moving: false,
            cam: (0, 0),
            clock: 0,
            hearts: 3,
            has_key: false,
            door_open: false,
            hurt_until: 0,
            slimes,
            map,
        };
        g.load_saved();
        g.cam = g.map.camera(g.p.x, g.p.y, (0, 0));
        g
    }

    fn open_door(&mut self) {
        let d = self.map.objects(Some("door")).remove(0);
        let _ = self.map.set_tile(self.ground, d.x / self.tile_w, d.y / self.tile_h, 7); // the open way
        self.door_open = true;
    }

    fn save(&self) {
        let s = format!("{},{},{},{},{}", self.p.x, self.p.y, self.hearts, self.has_key, self.door_open);
        let _ = game::save(0, Some(s.as_bytes()));
    }

    fn load_saved(&mut self) {
        let Some(s) = game::load(0) else { return };
        let s = String::from_utf8_lossy(&s);
        let f: Vec<&str> = s.split(',').collect();
        if f.len() != 5 {
            return;
        }
        let (Ok(x), Ok(y), Ok(h)) = (f[0].parse(), f[1].parse(), f[2].parse()) else { return };
        (self.p.x, self.p.y, self.hearts) = (x, y, h);
        self.has_key = f[3] == "true";
        if self.has_key {
            let key = self.map.objects(Some("key")).remove(0);
            self.map.object_set(key.index, key.x, key.y, false);
        }
        if f[4] == "true" {
            self.open_door();
        }
    }

    fn draw(&self, people: &Sheet, tiles: &Sheet) {
        pda::clear(Color::WHITE);
        let cam = self.cam;
        self.map.draw(game::Layers::Below, cam);
        for s in &self.slimes {
            people.draw(people.anim_frame(self.slime, self.clock, true), s.b.x - 2 - cam.0, s.b.y - 7 - cam.1, Flip::NONE);
        }
        let blink = self.clock < self.hurt_until && (self.clock / 100) % 2 == 0;
        if !blink {
            let n = self.face as usize;
            let frame = if self.moving { people.anim_frame(self.walk[n], self.clock, true) } else { n as u32 * 2 };
            people.draw(frame, self.p.x - 4 - cam.0, self.p.y - 8 - cam.1, Flip::NONE);
        }
        pda::fill_rect(0, 0, 74, 20, Color::WHITE);
        for i in 1..=3 {
            tiles.draw(if i <= self.hearts { 10 } else { 11 }, 2 + (i - 1) * 16, 2, Flip::NONE);
        }
        if self.has_key {
            tiles.draw(8, 54, 2, Flip::NONE);
        }
    }

    /// The slimes' turn: true when the last heart went.
    fn slimes_move(&mut self, dt: i32) -> bool {
        let (pcx, pcy) = centre(&self.p);
        for i in 0..self.slimes.len() {
            let s = &mut self.slimes[i];
            let (cx, cy) = centre(&s.b);
            s.think -= dt;
            if s.think <= 0 {
                // a new way twice a second, only when near
                s.think = 500;
                s.way.clear();
                if (pcx - cx).abs() + (pcy - cy).abs() < NEAR {
                    s.way = self.map.path((cx.div_euclid(16), cy.div_euclid(16)), (pcx.div_euclid(16), pcy.div_euclid(16)), false).unwrap_or_default();
                }
            }
            if let Some(&(col, row)) = s.way.first() {
                let (tx, ty) = (col * 16 + 8, row * 16 + 8);
                if (tx - cx).abs() <= 1 && (ty - cy).abs() <= 1 {
                    s.way.remove(0);
                } else {
                    glide(&self.map, &mut s.b, &mut s.f, toward(tx - cx, 1), toward(ty - cy, 1), SLIME_SPEED, dt);
                }
            }
            if self.clock >= self.hurt_until && s.b.overlaps(&self.p) {
                self.hearts -= 1;
                self.hurt_until = self.clock + 1200;
                let _ = game::tune(2, "T180 O3 C8 <C8", false);
                if self.hearts == 0 {
                    return true;
                }
            }
        }
        false
    }

    /// One frame: the end (true found, false lost) when it comes.
    fn frame(&mut self, dt: u32) -> Option<bool> {
        self.clock += dt;
        let pad = game::pad();
        let mut dx = pad.right as i32 - pad.left as i32;
        let mut dy = pad.down as i32 - pad.up as i32;
        if let Some((px, py)) = game::pen() {
            // toward the pen
            let (cx, cy) = centre(&self.p);
            dx = toward(px + self.cam.0 - cx, 4);
            dy = toward(py + self.cam.1 - cy, 4);
        }
        self.moving = dx != 0 || dy != 0;
        if dx != 0 {
            self.face = if dx < 0 { Face::Left } else { Face::Right };
        } else if dy != 0 {
            self.face = if dy < 0 { Face::Up } else { Face::Down };
        }
        let dt = dt as i32;
        let hit = glide(&self.map, &mut self.p, &mut self.f, dx, dy, SPEED, dt);
        let key = self.map.objects(Some("key")).remove(0);
        if key.visible && self.p.overlaps(&GameBox::new(key.x, key.y, key.w, key.h)) {
            self.map.object_set(key.index, key.x, key.y, false);
            self.has_key = true;
            let _ = game::tune(1, "T200 O5 C16 E16 G16", false);
        }
        if self.has_key && !self.door_open && (hit.top || hit.bottom || hit.left || hit.right) {
            let d = self.map.objects(Some("door")).remove(0);
            let (cx, cy) = centre(&self.p);
            if (cx - (d.x + 8)).abs() < 16 && (cy - (d.y + 8)).abs() < 16 {
                self.open_door();
                let _ = game::tune(1, "T160 O4 G8 >C8", false);
            }
        }
        let chest = self.map.objects(Some("chest")).remove(0);
        if self.p.overlaps(&GameBox::new(chest.x, chest.y, chest.w, chest.h)) {
            return Some(true);
        }
        if self.slimes_move(dt) {
            return Some(false);
        }
        self.cam = self.map.camera(self.p.x, self.p.y, self.cam);
        None
    }
}

impl Game {
    fn leave(&mut self) {
        if let Scene::Play(g) = &self.scene {
            g.save(); // left while playing: kept for Continue
        }
    }

    fn go(&mut self, scene: Scene) {
        self.leave();
        self.scene = scene;
        let _ = game::frames(0);
        ctl::clear();
        match self.scene {
            Scene::Title => {
                let _ = ctl::add(NEW_GAME, Kind::Button, Rect::new(70, 160, 100, 20), "New Game", 0);
                if game::saved(0).is_some() {
                    let _ = ctl::add(CONTINUE, Kind::Button, Rect::new(70, 130, 100, 20), "Continue", 0);
                }
            }
            Scene::Play(_) => {
                let _ = game::frames(20);
            }
            Scene::Finish(found) => {
                let _ = game::save(0, None);
                let _ = game::tune(1, if found { "T160 O5 C8 E8 G8 >C4" } else { "T120 O4 E8 D8 C4" }, false);
            }
        }
        pda::form_draw();
        self.draw();
    }

    fn draw(&self) {
        match &self.scene {
            Scene::Title => {
                // after the buttons: clears only above them
                pda::fill_rect(0, 0, SCREEN_W, 125, Color::WHITE);
                middle(40, "%NAME%", Font::Large);
                self.people.draw(0, SCREEN_W / 2 - 20, 80, Flip::NONE);
                self.people.draw(8, SCREEN_W / 2 + 4, 80, Flip::NONE);
                middle(104, "Find the key, open the door.", Font::Std);
            }
            Scene::Play(g) => g.draw(&self.people, &self.tiles),
            Scene::Finish(found) => {
                pda::clear(Color::WHITE);
                middle(70, if *found { "The chest is yours!" } else { "The slimes won." }, Font::Large);
                middle(110, if *found { "You found what the garden kept." } else { "Keep away from them next time." }, Font::Std);
                middle(170, "Tap to go on", Font::Bold);
            }
        }
    }
}

impl App for Game {
    fn start() -> Self {
        let mut g = Game {
            people: Sheet::load("pkg:people.tsj", 0, 0).expect("people.tsj"),
            tiles: Sheet::load("pkg:tiles.tsj", 0, 0).expect("tiles.tsj"),
            scene: Scene::Finish(false),
        };
        g.scene = Scene::Title;
        g.go(Scene::Title);
        g
    }

    fn event(&mut self, e: &Event) {
        match *e {
            Event::Redraw => self.draw(),
            Event::Control { id, .. } if matches!(self.scene, Scene::Title) => {
                if id == NEW_GAME {
                    let _ = game::save(0, None);
                }
                let g = Garden::new(&self.people);
                self.go(Scene::Play(g));
            }
            Event::Frame { dt, .. } => {
                let end = match &mut self.scene {
                    Scene::Play(g) => g.frame(dt),
                    _ => return,
                };
                match end {
                    Some(found) => {
                        self.scene = Scene::Finish(found); // finished: nothing to keep
                        self.go(Scene::Finish(found));
                    }
                    None => self.draw(),
                }
            }
            Event::PenDown { .. } if matches!(self.scene, Scene::Finish(_)) => self.go(Scene::Title),
            _ => {}
        }
    }

    fn stop(&mut self) {
        self.leave();
    }
}

pda::app!(Game);
