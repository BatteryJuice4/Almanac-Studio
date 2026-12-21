//! %NAME%: a box-pushing puzzle. Push every crate onto a mark, a square at a time, in three rooms
//! (level1.tmj ... level3.tmj, made in Studio's map editor: add a room by adding a map). Three
//! scenes, as an enum: the rooms, a room being played, and a room done.
#![no_std]

extern crate alloc;

use alloc::format;
use alloc::vec::Vec;
use pda::ctl::{self, Kind, Rect};
use pda::game::{self, Flip, Map, Sheet};
use pda::{menu, App, Color, Event, Font, SCREEN_W};

const ROOMS: i32 = 3;
/// The map's tile for a mark (tiles.tsj's tile 2, gid 3).
const FLOOR_MARK: u32 = 3;
const UNDO: u16 = 1;
const START_AGAIN: u16 = 2;
const TO_ROOMS: u16 = 3;
const NEXT_ROOM: u16 = 1;
const ROOMS_BUTTON: u16 = 2;

fn middle(y: i32, s: &str, font: Font) {
    pda::text(font, (SCREEN_W - pda::text_width(font, s)) / 2, y, s, Color::BLACK);
}

type Square = (i32, i32);

/// One move, to take back: where the mover was, and the crate it pushed with its square.
struct Step {
    mover: Square,
    crate_: Option<(usize, Square)>,
}

struct Room {
    n: i32,
    map: Map,
    marks: Vec<Square>,
    crates: Vec<Square>,
    mover: Square,
    moves: i32,
    history: Vec<Step>,
    /// The direction held, so one press is one move.
    held: Option<u8>,
}

enum Scene {
    Rooms,
    Play(Room),
    Solved { room: i32, moves: i32, place: Option<usize> },
}

struct Game {
    tiles: Sheet,
    scene: Scene,
}

impl Room {
    fn new(n: i32) -> Room {
        let map = Map::load(&format!("pkg:level{}.tmj", n)).expect("the room's map");
        let info = map.info();
        let ground = map.layer("ground").unwrap_or(0);
        let mut marks = Vec::new();
        for row in 0..info.rows {
            for col in 0..info.cols {
                if map.tile(ground, col, row) == FLOOR_MARK {
                    marks.push((col, row));
                }
            }
        }
        let crates = map.objects(Some("crate")).iter().map(|o| (o.x / 16, o.y / 16)).collect();
        let m = map.objects(Some("mover")).remove(0);
        Room { n, mover: (m.x / 16, m.y / 16), map, marks, crates, moves: 0, history: Vec::new(), held: Some(0) }
    }

    fn crate_at(&self, sq: Square) -> Option<usize> {
        self.crates.iter().position(|&c| c == sq)
    }

    fn wall(&self, (col, row): Square) -> bool {
        self.map.solid(col * 16 + 8, row * 16 + 8)
    }

    fn solved(&self) -> bool {
        self.crates.iter().all(|c| self.marks.contains(c))
    }

    fn draw(&self, tiles: &Sheet) {
        let ground = self.map.layer("ground").unwrap_or(0);
        self.map.draw(game::Layers::One(ground), (0, 0));
        for &(col, row) in &self.crates {
            tiles.draw(if self.marks.contains(&(col, row)) { 4 } else { 3 }, col * 16, row * 16, Flip::NONE);
        }
        tiles.draw(5, self.mover.0 * 16, self.mover.1 * 16, Flip::NONE);
        pda::fill_rect(0, 0, SCREEN_W, 16, Color::BLACK);
        pda::text(Font::Std, 4, 3, &format!("Room {}   Moves: {}", self.n, self.moves), Color::WHITE);
    }

    /// A step; true when it moved.
    fn try_step(&mut self, dc: i32, dr: i32) -> bool {
        let to = (self.mover.0 + dc, self.mover.1 + dr);
        if self.wall(to) {
            return false;
        }
        let c = self.crate_at(to);
        let beyond = (to.0 + dc, to.1 + dr);
        if c.is_some() && (self.wall(beyond) || self.crate_at(beyond).is_some()) {
            return false;
        }
        self.history.push(Step { mover: self.mover, crate_: c.map(|i| (i, self.crates[i])) });
        if let Some(i) = c {
            self.crates[i] = beyond;
            let _ = game::tune(1, if self.marks.contains(&beyond) { "T240 O6 C32 G32" } else { "T240 O4 C32" }, false);
        }
        self.mover = to;
        self.moves += 1;
        true
    }

    fn undo(&mut self) -> bool {
        let Some(h) = self.history.pop() else { return false };
        self.mover = h.mover;
        if let Some((i, sq)) = h.crate_ {
            self.crates[i] = sq;
        }
        self.moves -= 1;
        true
    }
}

impl Game {
    fn go(&mut self, scene: Scene) {
        self.scene = scene;
        let _ = game::frames(0);
        ctl::clear();
        menu::clear();
        match &self.scene {
            Scene::Rooms => {
                for room in 1..=ROOMS {
                    let label = match game::scores(&format!("room{}", room)).first() {
                        Some(best) => format!("Room {}  ({})", room, best.score),
                        None => format!("Room {}", room),
                    };
                    let _ = ctl::add(room as u16, Kind::Button, Rect::new(60, 90 + (room - 1) * 30, 120, 20), &label, 0);
                }
            }
            Scene::Play(_) => {
                let _ = menu::add("Room", UNDO, "Undo", Some('U'));
                let _ = menu::add("Room", START_AGAIN, "Start Again", None);
                let _ = menu::add("Room", TO_ROOMS, "Rooms", None);
                let _ = game::frames(20);
            }
            Scene::Solved { room, .. } => {
                let _ = game::tune(1, "T160 O5 C8 E8 G8 >C4", false);
                if *room < ROOMS {
                    let _ = ctl::add(NEXT_ROOM, Kind::Button, Rect::new(60, 150, 120, 20), "Next Room", 0);
                }
                let _ = ctl::add(ROOMS_BUTTON, Kind::Button, Rect::new(60, 180, 120, 20), "Rooms", 0);
            }
        }
        pda::form_draw();
        self.draw();
    }

    fn draw(&self) {
        match &self.scene {
            Scene::Rooms => {
                // after the buttons: clears only above them
                pda::fill_rect(0, 0, SCREEN_W, 85, Color::WHITE);
                middle(30, "%NAME%", Font::Large);
                middle(62, "Push the crates onto the marks.", Font::Std);
            }
            Scene::Play(r) => r.draw(&self.tiles),
            Scene::Solved { room, moves, place } => {
                pda::fill_rect(0, 0, SCREEN_W, 140, Color::WHITE);
                middle(50, &format!("Room {} done!", room), Font::Large);
                middle(90, &format!("{} moves", moves), Font::Std);
                if *place == Some(0) {
                    middle(110, "Your fewest yet!", Font::Bold);
                }
            }
        }
    }

    fn play(&mut self, n: i32) {
        self.go(Scene::Play(Room::new(n)));
    }

    /// After a change in the room: drawn, and the next scene when it is solved.
    fn moved(&mut self) {
        self.draw();
        if let Scene::Play(r) = &self.scene {
            if r.solved() {
                let (room, moves) = (r.n, r.moves);
                let place = game::add_score(&format!("room{}", room), "You", moves, true); // fewer are better
                self.go(Scene::Solved { room, moves, place });
            }
        }
    }

    fn step(&mut self, dc: i32, dr: i32) {
        if let Scene::Play(r) = &mut self.scene {
            if r.try_step(dc, dr) {
                self.moved();
            }
        }
    }

    fn undo(&mut self) {
        if let Scene::Play(r) = &mut self.scene {
            if r.undo() {
                self.draw();
            }
        }
    }

    fn frame(&mut self) {
        let Scene::Play(r) = &mut self.scene else { return };
        let pad = game::pad();
        let now = if pad.left {
            Some(1)
        } else if pad.right {
            Some(2)
        } else if pad.up {
            Some(3)
        } else if pad.down {
            Some(4)
        } else if pad.b {
            Some(5)
        } else {
            None
        };
        if now == r.held {
            return;
        }
        r.held = now;
        match now {
            Some(1) => self.step(-1, 0),
            Some(2) => self.step(1, 0),
            Some(3) => self.step(0, -1),
            Some(4) => self.step(0, 1),
            Some(5) => self.undo(),
            _ => {}
        }
    }
}

impl App for Game {
    fn start() -> Self {
        let mut g = Game { tiles: Sheet::load("pkg:tiles.tsj", 0, 0).expect("tiles.tsj"), scene: Scene::Rooms };
        g.go(Scene::Rooms);
        g
    }

    fn event(&mut self, e: &Event) {
        match *e {
            Event::Redraw => self.draw(),
            Event::Frame { .. } => self.frame(),
            Event::Control { id, .. } => match self.scene {
                Scene::Rooms => self.play(id as i32),
                Scene::Solved { room, .. } if id == NEXT_ROOM => self.play(room + 1),
                Scene::Solved { .. } => self.go(Scene::Rooms),
                _ => {}
            },
            Event::Menu(id) => match id {
                UNDO => self.undo(),
                START_AGAIN => {
                    if let Scene::Play(r) = &self.scene {
                        let n = r.n;
                        self.scene = Scene::Play(Room::new(n));
                        self.draw();
                    }
                }
                TO_ROOMS => self.go(Scene::Rooms),
                _ => {}
            },
            Event::PenDown { x, y } => {
                // a tap beside the mover: a step that way
                let Scene::Play(r) = &self.scene else { return };
                let (dc, dr) = (x.div_euclid(16) - r.mover.0, y.div_euclid(16) - r.mover.1);
                if dc.abs() > dr.abs() {
                    self.step(dc.signum(), 0);
                } else if dr != 0 {
                    self.step(0, dr.signum());
                }
            }
            _ => {}
        }
    }
}

pda::app!(Game);
