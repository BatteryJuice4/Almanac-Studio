// codeformat.cpp — see codeformat.h.
#include "codeformat.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QProcess>
#include <QRegularExpression>

#include "luacode.h"
#include "nativebuild.h"

namespace
{
// `name` in the file's folder or one above it.
QString fileAbove(const QString &path, const QString &name)
{
    QDir d = QFileInfo(path).absoluteDir();
    do {
        if (d.exists(name)) {
            return d.filePath(name);
        }
    } while (d.cdUp());
    return QString();
}

// The SDK's C style, for an app with none of its own (os/.clang-format).
const char *const kStyle =
    "--style={BasedOnStyle: LLVM, IndentWidth: 4, TabWidth: 4, UseTab: Never, "
    "ColumnLimit: 100, BreakBeforeBraces: Linux, AllowShortFunctionsOnASingleLine: Empty, "
    "AllowShortIfStatementsOnASingleLine: Never, AllowShortLoopsOnASingleLine: false, "
    "SortIncludes: Never}";
} // namespace

bool canFormat(const QString &path)
{
    static const QStringList kinds{"lua", "c", "h", "rs"};
    return kinds.contains(QFileInfo(path).suffix().toLower());
}

bool formatSource(const QString &path, const QString &text, QString *out, QString *error)
{
    const QString kind = QFileInfo(path).suffix().toLower();
    if (kind == "lua") {
        error->clear();
        *out = formatLua(text, error);
        return error->isEmpty();
    }
    const bool rust = kind == "rs";
    const QString name = rust ? "rustfmt" : "clang-format";
    const QString tool = findNativeTool(name);
    if (tool.isEmpty()) {
        *error =
            QObject::tr("This needs %1, which isn't installed: see Help > Build Tools.").arg(name);
        return false;
    }
    QStringList args;
    if (rust) {
        QString edition = "2021";
        const QString manifest = fileAbove(path, "Cargo.toml");
        QFile toml(manifest);
        if (!manifest.isEmpty() && toml.open(QIODevice::ReadOnly)) {
            static const QRegularExpression re("(?m)^\\s*edition\\s*=\\s*\"(\\d+)\"");
            QRegularExpressionMatch m = re.match(QString::fromUtf8(toml.readAll()));
            edition = m.hasMatch() ? m.captured(1) : edition;
        }
        args << "--edition" << edition << "--emit" << "stdout" << "--quiet";
    } else {
        const bool own = !fileAbove(path, ".clang-format").isEmpty() ||
                         !fileAbove(path, "_clang-format").isEmpty();
        args << (own ? "--style=file" : kStyle) << "--assume-filename=" + path;
    }
    QProcess p;
    p.setProcessEnvironment(nativeBuildEnv());
    p.setWorkingDirectory(QFileInfo(path).absolutePath()); // where rustfmt looks for its settings
    p.start(tool, args);
    p.write(text.toUtf8());
    p.closeWriteChannel();
    if (!p.waitForFinished(10000)) {
        p.kill();
        p.waitForFinished(1000);
        *error = QObject::tr("%1 didn't answer.").arg(name);
        return false;
    }
    const QString result = QString::fromUtf8(p.readAllStandardOutput());
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0 ||
        (result.isEmpty() && !text.trimmed().isEmpty())) {
        const QString said = QString::fromUtf8(p.readAllStandardError()).trimmed();
        *error = said.isEmpty() ? QObject::tr("%1 failed.").arg(name) : said.section('\n', 0, 3);
        return false;
    }
    *out = result;
    return true;
}
