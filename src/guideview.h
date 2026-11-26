// guideview.h — Studio's Guide tab: the SDK guide (guide.h) with its contents, links
// between pages, screenshots, back/forward, find in page, and "help on this call".
#pragma once

#include <QTextBrowser>
#include <QWidget>

#include "guide.h"

class QLineEdit;
class QToolButton;
class QTreeWidget;

class GuideBrowser : public QTextBrowser
{
    Q_OBJECT
  public:
    explicit GuideBrowser(const Guide *guide) : guide_(guide) {}
    QVariant loadResource(int type, const QUrl &name) override;

  private:
    const Guide *guide_;
};

class GuideView : public QWidget
{
    Q_OBJECT
  public:
    explicit GuideView(const QString &osDir, QWidget *parent = nullptr);
    const Guide &guide() const
    {
        return guide_;
    }
    QString page() const
    {
        return page_;
    }
    // Shows a page, scrolled to a heading (its mdBook id) or to text (a call's name).
    void showPage(const QString &file, const QString &fragment = QString(), bool record = true);
    // Help on pda.<name> / app.<name>: its page, scrolled to where it's described.
    // False if the guide doesn't mention it.
    bool showApi(const QString &api);
    GuideBrowser *browser() const
    {
        return text_;
    }

  private:
    void openLink(const QUrl &url);
    bool scrollToHeading(const QString &id);
    bool scrollToText(const QString &needle, bool preferTables);
    void findNext();
    void updateButtons();

    Guide guide_;
    QString page_;
    struct Place {
        QString file;
        int scroll = 0;
    };
    QVector<Place> back_, forward_;
    QTreeWidget *contents_;
    GuideBrowser *text_;
    QToolButton *backBtn_, *fwdBtn_, *webBtn_;
    QLineEdit *find_;
};
