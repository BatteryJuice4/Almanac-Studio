//! %NAME%: splits a bill. The screen is the form forms/main.form: open it to change it.
//! A control's event calls the method here that is named for it (BILL: `bill_changed`).
#![no_std]

extern crate alloc;

mod forms;

use alloc::format;
use forms::main::{BILL, EACH, PEOPLE, ROUND, TIP};
use pda::ctl;
use pda::{App, Event};

struct MyApp;

/// "42.5" as 4250 cents; 0 for what isn't an amount.
fn cents(s: &str) -> i64 {
    let (whole, part) = s.split_once('.').unwrap_or((s, ""));
    let part: i64 = format!("{part:0<2.2}").parse().unwrap_or(0);
    let whole: i64 = if whole.is_empty() { 0 } else { whole.parse().unwrap_or(-1) };
    if whole < 0 {
        return 0;
    }
    whole * 100 + part
}

impl MyApp {
    fn show(&self) {
        let value = |id| i64::from(ctl::value(id).unwrap_or(0));
        let all = cents(&ctl::field_text(BILL)) * (100 + value(TIP)) / 100;
        let people = value(PEOPLE).max(1);
        let mut each = (all + people - 1) / people;
        if value(ROUND) != 0 {
            each = (each + 99) / 100 * 100;
        }
        let _ = ctl::set_text(EACH, &format!("Each pays {}.{:02}", each / 100, each % 100));
        ctl::draw(EACH);
    }
}

impl App for MyApp {
    fn start() -> Self {
        let _ = forms::main::create::<MyApp>();
        let app = MyApp;
        app.show();
        app
    }

    fn event(&mut self, e: &Event) {
        if let Event::Control { id, value, .. } = *e {
            forms::main::control(self, id, value);
        }
    }
}

/// What the controls of forms/main do.
impl forms::main::Events for MyApp {
    fn bill_changed(&mut self) {
        self.show();
    }

    fn tip_changed(&mut self, _value: i32) {
        self.show();
    }

    fn people_changed(&mut self, _value: i32) {
        self.show();
    }

    fn round_changed(&mut self, _on: bool) {
        self.show();
    }
}

pda::app!(MyApp);
