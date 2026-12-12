// aichat.h — the conversation behind the AI panel (docs/ai.md), without a window: it sends
// what the user writes to the chosen provider (a plugin's, studio.ai_provider), runs the
// tools the AI asks for (mcpserver.h, the same ones other AI programs get), and counts what
// it uses. It knows no AI by name: providers are all the same to it.
#pragma once

#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QVector>

#include "pluginworld.h"

class McpServer;
class PluginHost;

// What one provider used in this calendar month, and the user's limits for a month.
struct AiUsage {
    qint64 input = 0, output = 0; // tokens
    double cost = 0;
    QString currency; // empty: the provider gave no costs
    static AiUsage thisMonth(const QString &provider);
    static void add(const QString &provider, const AiUsage &u);
    static double costLimit(const QString &provider); // 0: none
    static qint64 tokenLimit(const QString &provider);
    static void setLimits(const QString &provider, double cost, qint64 tokens);
    // Why no more may be used this month, or empty.
    static QString over(const QString &provider);
    QString text() const; // "12,000 tokens, 0.04 USD"
};

// A line of the conversation, as shown.
struct AiEntry {
    enum Kind { User, Answer, Tool, Note, Error };
    Kind kind = Note;
    QString text;          // Answer: Markdown; Tool: what it is about ("main.lua")
    QString tool;          // Tool: its title
    QString path;          // Tool: the project's file it is about, if one
    bool running = false;  // Tool: no result yet; Answer: more may come
    bool failed = false;   // Tool
    QVector<QImage> images; // User: attached; Tool: what the AI got to see
};

class AiChat : public QObject
{
    Q_OBJECT
  public:
    struct Provider {
        QPointer<PluginHost> host;
        QString key, plugin; // key: "plugin.id", for the settings; plugin: its name
        AiProviderInfo info;
        QVector<AiModel> models;
        QString status; // why it can't be used now
    };
    explicit AiChat(McpServer *tools, QObject *parent = nullptr);

    // From the plugins (PluginWindow).
    void addProvider(PluginHost *host, const AiProviderInfo &p);
    void setModels(PluginHost *host, const QString &id, const QVector<AiModel> &models);
    void setStatus(PluginHost *host, const QString &id, const QString &text);
    void said(PluginHost *host, int request, const QJsonObject &event);
    void gone(PluginHost *host);

    const QVector<Provider> &providers() const
    {
        return providers_;
    }
    const Provider *current() const; // nullptr: there is none
    QString model() const;
    void choose(const QString &key);
    void chooseModel(const QString &id);

    void send(const QString &text, const QVector<QImage> &images = {});
    void goOn(); // asks again after a failure, or after a pause for many tool calls
    bool canGoOn() const;
    void stop();
    void clear(); // a new conversation
    // The conversation as it is kept (aikeep.h), and one kept earlier in its place.
    QJsonObject toJson() const;
    bool restore(const QJsonObject &kept);
    QString title() const; // the first question, shortened
    bool isBusy() const
    {
        return request_ != 0 || toolsLeft_;
    }
    const QVector<AiEntry> &entries() const
    {
        return entries_;
    }
    const AiUsage &used() const // by this conversation
    {
        return used_;
    }
    const QJsonArray &messages() const
    {
        return messages_;
    }
    void setRounds(int n) // answers with tool calls in a row before it pauses
    {
        maxRounds_ = n;
    }

  signals:
    void providersChanged(); // also the choice, models and status
    void added();            // an entry at the end
    void changed();          // the last entry
    void cleared();
    void stateChanged(); // busy or not, and what it used

    friend class TestAi;

  private:
    QJsonArray toSend(const QString &provider) const;
    Provider *find(PluginHost *host, const QString &id);
    void add(const AiEntry &e);
    void ask();
    void finishAnswer(const QString &reason);
    void nextTool(int i);
    void endTools();
    void fail(const QString &why);
    void endText(); // the text entry gets no more

    McpServer *tools_;
    QVector<Provider> providers_;
    QString chosen_;
    QJsonArray messages_; // the conversation in the neutral format (docs/ai.md)
    QVector<AiEntry> entries_;
    AiUsage used_;
    int last_ = 0, request_ = 0; // the request being answered, 0: none
    QPointer<PluginHost> asked_;
    QString askedKey_;
    QJsonArray answer_, calls_, results_; // of the answer being given
    bool toolsLeft_ = false;              // tools are running
    int turn_ = 0;                        // goes up at each stop: late results are dropped
    int rounds_ = 0, maxRounds_ = 30;
};
