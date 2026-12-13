//! %NAME%: a list that is kept on the card: New, Edit and Delete.
//! Each item is a line of the file list.txt in the app's own folder.
#![no_std]

extern crate alloc;

use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;
use pda::ctl::{self, Kind, Rect};
use pda::{AlertKind, App, Event};

const LIST: u16 = 1;
const NEW: u16 = 2;
const EDIT: u16 = 3;
const DELETE: u16 = 4;

const FILE: &str = "list.txt";

struct MyApp {
    items: Vec<String>,
}

impl MyApp {
    /// Saved after every change, so that nothing is lost if the battery runs out.
    fn save(&self) {
        if pda::fs::write(FILE, self.items.join("\n")).is_err() {
            pda::alert(AlertKind::Error, "Not Saved", "The list could not be saved.", "OK");
        }
    }

    fn show(&self, chosen: Option<usize>) {
        let _ = ctl::set_items(LIST, &self.items);
        let _ = ctl::set_value(LIST, chosen.map_or(-1, |row| row as i32));
        ctl::draw(LIST);
    }

    /// The text typed, unless Cancel or nothing.
    fn ask(title: &str, text: &str) -> Option<String> {
        pda::dialog::prompt(title, "Item:", text, pda::dialog::Input::Text, 60).filter(|s| !s.is_empty())
    }

    fn control(&mut self, id: u16) {
        if id == NEW {
            if let Some(text) = Self::ask("New Item", "") {
                self.items.push(text);
                self.save();
                self.show(Some(self.items.len() - 1));
            }
            return;
        }
        // the chosen row, if there is one
        let row = ctl::value(LIST).unwrap_or(-1) as usize;
        let Some(item) = self.items.get(row) else {
            return;
        };
        if id == EDIT {
            if let Some(text) = Self::ask("Edit Item", item) {
                self.items[row] = text;
                self.save();
                self.show(Some(row));
            }
        } else if id == DELETE {
            let question = format!("Delete \"{item}\"?");
            if pda::alert(AlertKind::Confirm, "Delete", &question, "Delete|Cancel") == Some(0) {
                self.items.remove(row);
                self.save();
                self.show(None);
            }
        }
    }
}

impl App for MyApp {
    fn start() -> Self {
        pda::title("%NAME%");
        let _ = ctl::add(LIST, Kind::List, Rect::new(4, 22, 232, 190), "", 0);
        let _ = ctl::add(NEW, Kind::Button, Rect::new(4, 218, 50, 18), "New", 0);
        let _ = ctl::add(EDIT, Kind::Button, Rect::new(60, 218, 50, 18), "Edit", 0);
        let _ = ctl::add(DELETE, Kind::Button, Rect::new(116, 218, 60, 18), "Delete", 0);
        let file = pda::fs::read_to_string(FILE).unwrap_or_default();
        let app = MyApp {
            items: file.lines().filter(|l| !l.is_empty()).map(String::from).collect(),
        };
        app.show(None);
        app
    }

    fn event(&mut self, e: &Event) {
        if let Event::Control { id, .. } = *e {
            self.control(id);
        }
    }
}

pda::app!(MyApp);
