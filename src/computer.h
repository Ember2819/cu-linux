#pragma once

#include <QJsonObject>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QProcess>
#include <QSize>
#include <QStringList>
#include <QVariantAnimation>
#include <functional>
#include <memory>

#include "desktops.h"
#include "virtualpointer.h"

// Shows the agent's fluffy cursor where the agent points, in the Screen's
// global coordinates: on the user's screen through the overlay, or inside an
// agent desktop through a cursor host running there.
class CursorView {
public:
    virtual ~CursorView() = default;
    virtual void show(const QPointF &at) = 0;
    virtual void move(const QPointF &to) = 0;
    virtual void click() = 0;
    virtual void hide() = 0;
};

// The agent's hands and eyes: the tools, done on a Screen. Everything
// the agent points at is in the pixels of its latest screenshot, which is at
// most maxWidth wide; each action ends with a fresh screenshot, so the agent
// sees what it did without asking.
class Computer : public QObject {
    Q_OBJECT

public:
    using Done = std::function<void(const QJsonObject &result)>;

    static constexpr int maxWidth = 1280;

    explicit Computer(QObject *parent = nullptr);
    ~Computer() override;

    // Starts working on a screen, drawing the cursor with view (may be null).
    bool begin(const Screen &screen, CursorView *view, QString *error, bool guide = false);
    void setSpeed(const QString &speed) { m_speed = speed; }
    static QStringList keyArguments(const QString &chord);
    static bool guideTool(const QString &name);
    void end();
    bool active() const { return m_active; }
    Screen screen() const { return m_screen; }

    // Runs a tool. The result is an MCP tool result: content and isError.
    void call(const QString &tool, const QJsonObject &arguments, const Done &done);

    // The tool definitions, as MCP lists them.
    static QJsonArray tools();

    // The size screenshots of a screen come out at.
    static QSize imageSize(const QSize &screen);
    // A point in screenshot pixels, on the screen, in global coordinates.
    QPointF toGlobal(const QPointF &image) const;

    // A desktop entry's command for an app named the way a person would
    // (its name or its id), with field codes removed. Empty when none matches.
    static QString findApp(const QString &name, const QStringList &applicationDirs, QString *found = nullptr);
    static QStringList applicationDirs();
    // Browsers keep one copy running and hand new windows to it, which would
    // put them on the user's screen; on an agent desktop each gets a profile
    // of its own, so it starts there.
    static QString isolateBrowser(const QString &command, const QString &profiles);

    // What the agent is doing, for the pill to say.
    static QString describe(const QString &tool, const QJsonObject &arguments);

signals:
    void highlighted(const QPointF &position, const QString &label);
    void acting(const QString &description);

private:
    void perform(const QString &tool, const QJsonObject &arguments, const Done &done);
    void screenshot(const QString &note, const Done &done, const QRect &crop = {});
    void capture(const QString &note, const Done &done, const QRect &crop);
    void focusedWindow(const std::function<void(QString)> &ready);
    QProcess *helper(const QString &program, const QStringList &args, int timeout,
                     const std::function<void(bool, QByteArray, QString)> &finished);
    int delay(int balanced) const;
    void moveTo(const QPointF &to, int extraMs, const std::function<void()> &arrived);
    void click(unsigned button, const QPointF &at, int count, const Done &done);
    void press(unsigned button, int count, const Done &done);
    void drag(const QPointF &from, const QPointF &to, const Done &done);
    void keyboard(const QStringList &args, const QByteArray &input, const Done &done);
    void launch(const QString &name, const Done &done);
    void afterAction(const QString &note, int settleMs, const Done &done);
    bool point(const QJsonObject &arguments, const QString &x, const QString &y, QPointF *out, QString *error) const;

    // Timer and process callbacks are scoped to exactly one run.
    std::unique_ptr<QObject> m_run;
    QPointer<QProcess> m_helper;
    QString m_speed = "balanced";
    QString m_focus;
    bool m_observed = false;
    bool m_guide = false;
    bool m_active = false;
    Screen m_screen;
    CursorView *m_view = nullptr;
    VirtualPointer m_pointer;
    QPointF m_position;
    bool m_cursorShown = false;
    QPointer<QVariantAnimation> m_animation;
};

QJsonObject toolText(const QString &text, bool error = false);
