#include "agentcursor.h"

#include <cmath>

AgentCursor::AgentCursor(QObject *parent) : QObject(parent) {
    m_expiry.setSingleShot(true);
    connect(&m_expiry, &QTimer::timeout, this, &AgentCursor::clearHighlight);
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &AgentCursor::next);
}

void AgentCursor::highlight(const QPointF &position, const QString &label) {
    m_marker = position;
    m_label = label;
    m_expiry.start(20000);
    emit highlightChanged();
}

void AgentCursor::clearHighlight() {
    if (m_label.isEmpty())
        return;
    m_expiry.stop();
    m_label.clear();
    emit highlightChanged();
}

void AgentCursor::setArea(const QSizeF &area) {
    if (area == m_area || area.isEmpty())
        return;
    m_area = area;
    emit areaChanged();
}

void AgentCursor::showAt(qreal x, qreal y) {
    // Active first, so the overlay knows to jump to the position that follows
    // rather than travel there.
    setActive(true);
    m_position = QPointF(x, y);
    emit positionChanged();
}

void AgentCursor::hide() { setActive(false); }

void AgentCursor::moveTo(qreal x, qreal y) {
    const QPointF to(x, y);
    if (to == m_position)
        return;
    m_position = to;
    emit positionChanged();
}

void AgentCursor::click() {
    if (m_active)
        emit clicked(m_position);
}

QList<AgentCursor::Step> AgentCursor::demoScript() const {
    const qreal w = m_area.width(), h = m_area.height();
    // Beside the pill, which sits on the right edge halfway down.
    const QPointF home(w - 140, h / 2);
    const QPointF center(w / 2, h / 2);

    QList<Step> steps;
    steps << Step{Step::ShowAt, home, 500};
    steps << Step{Step::Move, center, 700};

    // A figure eight across the middle of the screen, in short hops the
    // overlay's spring smooths into a curve.
    const qreal rx = w * 0.3, ry = h * 0.22;
    const int hops = 48;
    for (int i = 1; i <= hops; ++i) {
        const qreal t = 2 * M_PI * i / hops;
        const qreal d = 1 + std::sin(t) * std::sin(t);
        steps << Step{Step::Move, QPointF(center.x() + rx * std::cos(t) / d, center.y() + ry * std::sin(t) * std::cos(t) / d), 70};
    }

    // Three stops to click on, the way it will point at things.
    for (const QPointF &spot : {QPointF(w * 0.25, h * 0.3), QPointF(w * 0.6, h * 0.7), QPointF(w * 0.75, h * 0.25)}) {
        steps << Step{Step::Move, spot, 650};
        steps << Step{Step::Click, spot, 450};
    }

    steps << Step{Step::Move, home, 700};
    steps << Step{Step::Hide, home, 0};
    return steps;
}

void AgentCursor::runDemo() {
    m_timer.stop();
    m_script = demoScript();
    emit demoRunningChanged();
    next();
}

void AgentCursor::stopDemo() {
    const bool was = demoRunning();
    m_script.clear();
    m_timer.stop();
    hide();
    if (was)
        emit demoRunningChanged();
}

void AgentCursor::next() {
    if (m_script.isEmpty()) {
        emit demoRunningChanged();
        return;
    }
    const Step step = m_script.takeFirst();
    switch (step.kind) {
    case Step::ShowAt:
        showAt(step.point.x(), step.point.y());
        break;
    case Step::Move:
        moveTo(step.point.x(), step.point.y());
        break;
    case Step::Click:
        click();
        break;
    case Step::Hide:
        hide();
        break;
    }
    m_timer.start(step.waitMs);
}

void AgentCursor::setActive(bool active) {
    if (m_active == active)
        return;
    m_active = active;
    emit activeChanged();
}
