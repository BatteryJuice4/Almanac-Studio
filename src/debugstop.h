// debugstop.h — where an app stopped in the debugger: the call stack, each frame with its
// variables. The same for Lua (the simulator's debugger) and for C and Rust (gdb).
#pragma once

#include <QMetaType>
#include <QString>
#include <QVector>

struct DebugVar {
    QString name, value;
    bool upvalue = false; // an enclosing function's (Lua), or the file's own (C, Rust)
};
struct DebugFrame {
    QString function, file; // file: "<id>/main.lua"
    int line = 0;
    QVector<DebugVar> vars;
};
struct DebugStop {
    QString reason; // "breakpoint", "step", "pause", "crash"
    QString detail; // a crash: "Segmentation fault"
    QVector<DebugFrame> frames;
};
Q_DECLARE_METATYPE(DebugStop)
