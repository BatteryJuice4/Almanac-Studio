// guide.h — the SDK guide ("Making Apps for Almanac", os/sdk/docs) read straight from its
// Markdown, for Studio's Guide tab: the contents from SUMMARY.md, pages with mdBook's
// {{#include}} filled in, figures as plain Markdown images, and the screenshots cropped
// from the screenshot tests' references as images.txt says (what tools/docimages.py
// does), so neither mdBook nor Python is needed.
#pragma once

#include <QImage>
#include <QMap>
#include <QString>
#include <QVector>

struct GuidePage {
    QString title;
    QString file;  // relative to sdk/docs/src, e.g. "tutorial.md"
    int level = 0; // 0 = chapter, 1 = under the one before
};

class Guide
{
  public:
    explicit Guide(const QString &osDir);
    bool isValid() const
    {
        return !pages_.isEmpty();
    }
    const QVector<GuidePage> &pages() const
    {
        return pages_;
    }
    QString title(const QString &file) const;
    // The page as Markdown Qt can show (includes filled in, figures as images).
    QString markdown(const QString &file) const;
    // A screenshot named in the pages (img/<name>.png), or a null image. `scale` 0 is
    // images.txt's (the web guide's); Studio shows them at 1, the device's own pixels.
    QImage image(const QString &name, int scale = 0) const;
    // The page that documents pda.<name> or app.<name> ("pda.button"), or empty.
    QString pageFor(const QString &api) const;
    // The built HTML guide's page, if tools/docs.sh has been run.
    QString builtPage(const QString &file) const;

  private:
    QString include(const QString &fromDir, const QString &spec) const;

    QString os_, src_;
    QVector<GuidePage> pages_;
    struct Shot {
        QString ref, crop;
        int scale = 2;
    };
    QMap<QString, Shot> shots_;
};
