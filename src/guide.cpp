#include "guide.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

namespace
{
QString readText(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}
} // namespace

Guide::Guide(const QString &osDir) : os_(osDir), src_(osDir + "/sdk/docs/src")
{
    // SUMMARY.md: "[Title](file.md)" lines; "- " items, indented ones under the last.
    static const QRegularExpression item(R"(^(\s*)(?:- )?\[([^\]]+)\]\(([^)]+\.md)\))");
    for (const QString &line : readText(src_ + "/SUMMARY.md").split('\n')) {
        QRegularExpressionMatch m = item.match(line);
        if (m.hasMatch()) {
            pages_.append({m.captured(2), m.captured(3), m.captured(1).size() >= 2 ? 1 : 0});
        }
    }
    // images.txt: NAME.png REF [app|full|X,Y,W,H] [scale]
    for (const QString &line : readText(os_ + "/sdk/docs/images.txt").split('\n')) {
        QStringList w = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        if (w.size() < 2 || w[0].startsWith('#')) {
            continue;
        }
        Shot s;
        s.ref = w[1];
        s.crop = w.value(2, "app");
        s.scale = w.size() > 3 ? w[3].toInt() : 2;
        shots_.insert(w[0], s);
    }
}

QString Guide::title(const QString &file) const
{
    for (const GuidePage &p : pages_) {
        if (p.file == file) {
            return p.title;
        }
    }
    return QString();
}

// "{{#include path[:anchor]}}": the file, or the lines between "ANCHOR: name" and
// "ANCHOR_END: name"; mdBook drops every ANCHOR line either way.
QString Guide::include(const QString &fromDir, const QString &spec) const
{
    QString path = spec.section(':', 0, 0).trimmed(), anchor = spec.section(':', 1).trimmed();
    QStringList lines = readText(QDir(fromDir).filePath(path)).split('\n');
    QStringList out;
    bool in = anchor.isEmpty();
    static const QRegularExpression marker(R"(ANCHOR(_END)?:\s*(\S+))");
    for (const QString &l : lines) {
        QRegularExpressionMatch m = marker.match(l);
        if (m.hasMatch()) {
            if (m.captured(2) == anchor) {
                in = m.captured(1).isEmpty();
            }
            continue;
        }
        if (in) {
            out << l;
        }
    }
    while (!out.isEmpty() && out.last().trimmed().isEmpty()) {
        out.removeLast();
    }
    return out.join('\n');
}

QString Guide::markdown(const QString &file) const
{
    QString path = QDir(src_).filePath(file);
    QString md = readText(path);
    static const QRegularExpression inc(R"(\{\{#include\s+([^}]+)\}\})");
    QString dir = QFileInfo(path).absolutePath();
    for (int guard = 0; guard < 20; guard++) {
        QRegularExpressionMatch m = inc.match(md);
        if (!m.hasMatch()) {
            break;
        }
        md.replace(m.capturedStart(), m.capturedLength(), include(dir, m.captured(1)));
    }
    // Figures: <div class="shots"><figure><img ... src="img/x.png" alt="a">
    // <figcaption>c</figcaption></figure>...</div> -> images side by side, captions under.
    static const QRegularExpression div(R"(<div class="shots">(.*?)</div>)",
                                        QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression fig(R"((<img[^>]*>)(?:\s*<figcaption>(.*?)</figcaption>)?)",
                                        QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression src(R"re(\bsrc="([^"]+)")re"), alt(R"re(\balt="([^"]*)")re");
    for (int guard = 0; guard < 200; guard++) {
        QRegularExpressionMatch d = div.match(md);
        if (!d.hasMatch()) {
            break;
        }
        QStringList imgs, caps;
        auto it = fig.globalMatch(d.captured(1));
        while (it.hasNext()) {
            QRegularExpressionMatch f = it.next();
            imgs << QString("![%1](%2)")
                        .arg(alt.match(f.captured(1)).captured(1),
                             src.match(f.captured(1)).captured(1));
            if (!f.captured(2).trimmed().isEmpty()) {
                caps << f.captured(2).trimmed();
            }
        }
        QString rep = imgs.join(QStringLiteral("&nbsp;&nbsp;"));
        if (!caps.isEmpty()) {
            rep += "\n\n*" + caps.join(QStringLiteral(" · ")) + "*";
        }
        md.replace(d.capturedStart(), d.capturedLength(), "\n" + rep + "\n");
    }
    return md;
}

QImage Guide::image(const QString &name, int scale) const
{
    QString n = QFileInfo(name).fileName();
    auto it = shots_.find(n);
    if (it == shots_.end()) {
        return QImage(QDir(src_).filePath(name)); // a picture kept with the pages
    }
    QImage im(os_ + "/tests/ui/ref/" + it->ref + ".png");
    if (im.isNull()) {
        return im;
    }
    if (it->crop == "app") {
        im = im.copy(0, 0, 240, 240);
    } else if (it->crop != "full") {
        QStringList c = it->crop.split(',');
        if (c.size() == 4) {
            im = im.copy(c[0].toInt(), c[1].toInt(), c[2].toInt(), c[3].toInt());
        }
    }
    int k = scale > 0 ? scale : it->scale;
    if (k > 1) {
        im = im.scaled(im.size() * k, Qt::IgnoreAspectRatio, Qt::FastTransformation);
    }
    return im;
}

QString Guide::pageFor(const QString &api) const
{
    static const QRegularExpression ok(R"(^(pda|app)\.[A-Za-z_][A-Za-z0-9_]*$)");
    if (api.startsWith("studio.") || api.startsWith("test.")) { // a plugin's calls
        const QRegularExpression call("\\b" + QRegularExpression::escape(api) + "[({]");
        return call.match(markdown("studio-plugins.md")).hasMatch() ? "studio-plugins.md" : QString();
    }
    if (!ok.match(api).hasMatch()) {
        return QString();
    }
    QRegularExpression word("(^|[`\\s(])" + QRegularExpression::escape(api) + "\\b",
                            QRegularExpression::MultilineOption);
    // The reference first; then whichever chapter mentions it.
    QVector<QString> order{"reference.md"};
    for (const GuidePage &p : pages_) {
        if (p.file != "reference.md") {
            order << p.file;
        }
    }
    // The reference's app table lists app.<name> as `<name>(...)`.
    QRegularExpression callback("`" + QRegularExpression::escape(api.section('.', 1)) + "\\(");
    if (api.startsWith("app.") && callback.match(markdown("reference.md")).hasMatch()) {
        return "reference.md";
    }
    for (const QString &f : order) {
        if (word.match(markdown(f)).hasMatch()) {
            return f;
        }
    }
    return QString();
}

QString Guide::builtPage(const QString &file) const
{
    QString html = os_ + "/build-docs/" + QString(file).replace(".md", ".html");
    return QFileInfo::exists(html) ? html : QString();
}
