// formcode.h — a form's code for C and Rust apps, and the files a form is saved as.
//
// The designer keeps a form in forms/<name>.form (form.h) and writes the app's code from
// it (user, 2026-12-11): Lua forms/<name>.lua (Form::toLua), C src/forms/<name>.c + .h,
// Rust src/forms/<name>.rs. The C and Rust code make the same calls, in the same order,
// as the device's Lua binding (os/firmware/lua/lua_pda.c) makes for the Lua module, so a
// form looks the same in all three (tests/test_formcode.cpp compares the screens).
//
// Each has a dispatcher for the controls' events (form.h, EventDef) that calls handlers
// the app writes: C on_<handler>(...) (weak empty ones are made, so leaving one out is
// fine), Rust methods of the form's Events trait (empty by default), Lua app.<handler>.
#pragma once

#include <QByteArray>
#include <QString>

#include "form.h"
#include "project.h"

struct FormCode {
    QByteArray c, h; // C: src/forms/<name>.c and .h
    QByteArray rust; // Rust: src/forms/<name>.rs
};

// The C and Rust code for a form named `name` (a-z, 0-9, _).
FormCode formToC(const Form &form, const QString &name);
QByteArray formToRust(const Form &form, const QString &name);

// The C names: MAIN_PLUS (ids), main_form_create(), main_form_control(), on_plus_tapped().
QString cIdName(const QString &form, const QString &control);
QString cHandler(const QString &handler);
// main_name_text: the buffer with a field's text.
QString cFieldText(const QString &form, const QString &control);

// The files a form's code goes in, package-relative, for a project's language.
QStringList formCodeFiles(Project::Lang lang, const QString &name);

// Saves forms/<name>.form and writes its code for the project's language: Lua the module;
// C the .c/.h, its .c added to CMakeLists.txt's pda_native_app(); Rust the .rs, a line in
// src/forms/mod.rs and `mod forms;` in src/lib.rs. *notes gets what was changed besides.
bool saveForm(const Project &p, const QString &name, const Form &form, QString *error,
              QStringList *notes = nullptr);

// Removes a form's code files (when the form is deleted or renamed), its line in
// CMakeLists.txt or mod.rs too.
void removeFormCode(const Project &p, const QString &name);

// ---- Handlers in the app's own code ---------------------------------------------------
// The file the handlers go in: main.lua, src/main.c, src/lib.rs.
QString handlerFile(const Project &p);
// `source` with control c's handler in it (added at the end, or in the Rust impl block for
// the form's Events, made if missing); *line is the 1-based line of its body. If the
// handler is there already, source is unchanged and *line is where it is. Rust needs the
// app's type (`pda::app!(Tally)`); false and *error if it can't be found.
bool addHandler(Project::Lang lang, const QString &form, const FormControl &c, QString *source,
                int *line, QString *error);
// Lua only: `source` (main.lua) with the form made in app.start and its events passed on in
// app.control. False and *error if it isn't laid out as the template is: then the user does
// it (wiringHint). Nothing changes if the form is used there already.
bool connectForm(const QString &form, QString *source, QString *error);
// The code that makes and connects a form, for the app's start and control functions
// (shown when a form is made, and by the designer's Use in Code).
QString wiringHint(Project::Lang lang, const QString &form);
