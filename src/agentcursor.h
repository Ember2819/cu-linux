#pragma once

#include <QList>
#include <QObject>
#include <QPointF>
#include <QSizeF>
#include <QTimer>

// The agent's own pointer: a fluffy cursor drawn on a click-through overlay,
// beside the user's real one, so it's always clear what the agent is doing.
// The agent moves it in screen pixels; the overlay springs it smoothly to
// wherever it was last sent. A guide marker can also appear independently.
class AgentCursor : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString label READ label NOTIFY highlightChanged)
    Q_PROPERTY(QPointF marker READ marker NOTIFY highlightChanged)
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(QPointF position READ position NOTIFY positionChanged)
    // The overlay's size, which the overlay reports; the demo is laid out in it.
    Q_PROPERTY(QSizeF area READ area WRITE setArea NOTIFY areaChanged)
    Q_PROPERTY(bool demoRunning READ demoRunning NOTIFY demoRunningChanged)

public:
    explicit AgentCursor(QObject *parent = nullptr);

    QString label() const { return m_label; }
    QPointF marker() const { return m_marker; }
    void highlight(const QPointF &position, const QString &label);
    Q_INVOKABLE void clearHighlight();
    bool active() const { return m_active; }
    QPointF position() const { return m_position; }
    QSizeF area() const { return m_area; }
    void setArea(const QSizeF &area);
    bool demoRunning() const { return !m_script.isEmpty() || m_timer.isActive(); }

    // Appears at a point, without travelling there.
    Q_INVOKABLE void showAt(qreal x, qreal y);
    Q_INVOKABLE void hide();
    Q_INVOKABLE void moveTo(qreal x, qreal y);
    Q_INVOKABLE void click();

    // A loop around the screen with a few clicks, starting and ending beside
    // the pill, then the cursor goes away. Calling it again restarts it.
    Q_INVOKABLE void runDemo();
    Q_INVOKABLE void stopDemo();

    struct Step {
        enum Kind { ShowAt, Move, Click, Hide } kind;
        QPointF point;
        int waitMs = 0;
    };
    // The demo's steps for the current area; public so tests can check them.
    QList<Step> demoScript() const;

signals:
    void highlightChanged();
    void activeChanged();
    void positionChanged();
    void areaChanged();
    void demoRunningChanged();
    void clicked(const QPointF &at);

private:
    void next();
    void setActive(bool active);

    QPointF m_marker;
    QString m_label;
    QTimer m_expiry;
    bool m_active = false;
    QPointF m_position;
    QSizeF m_area{1920, 1080};
    QList<Step> m_script;
    QTimer m_timer;
};
