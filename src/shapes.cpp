#include "shapes.h"

#include "dither.h"

#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QQmlEngine>
#include <QUrl>

#include <cmath>
#include <functional>
#include <limits>

namespace {

constexpr double tau = 2 * M_PI;

using Radius = std::function<double(double)>;

// Rounds corners by smoothing r(θ) with a circular, triangular-weighted moving
// average `width` samples wide.
QVector<double> smooth(const QVector<double> &r, double width) {
    if (width < 1)
        return r;
    const int n = r.size();
    const int half = int(std::floor(width));
    QVector<double> out(n);
    for (int i = 0; i < n; ++i) {
        double sum = 0, weights = 0;
        for (int k = -half; k <= half; ++k) {
            const double w = 1.0 - std::abs(k) / double(half + 1);
            sum += r[((i + k) % n + n) % n] * w;
            weights += w;
        }
        out[i] = sum / weights;
    }
    return out;
}

// Sample i sits at angle i/samples·τ − 90°; fn's angle 0 lands at `rotate` degrees.
QVector<double> radial(const Radius &fn, double round, double rotate) {
    QVector<double> r(Shapes::samples);
    for (int i = 0; i < Shapes::samples; ++i)
        r[i] = fn(double(i) / Shapes::samples * tau - M_PI / 2 - rotate * M_PI / 180);
    return smooth(r, round * Shapes::samples * 0.06);
}

// Scalloped shapes: `lobes` between `inner` and 1; gamma < 1 fattens the lobes.
QVector<double> star(int lobes, double inner, double gamma, double round, double rotate = -90) {
    return radial([=](double a) { return inner + (1 - inner) * std::pow(0.5 + 0.5 * std::cos(lobes * a), gamma); },
                  round, rotate);
}

// A regular polygon with `sides`, rounded.
QVector<double> polygon(int sides, double round, double rotate = -90) {
    return radial(
        [=](double a) {
            const double segment = tau / sides;
            const double local = std::fmod(std::fmod(a, segment) + segment, segment) - segment / 2;
            return std::cos(M_PI / sides) / std::cos(local);
        },
        round, rotate);
}

// A w × h rectangle, rounded. Division by a zero cosine is infinity, which
// the min() passes over, as the JavaScript original does.
QVector<double> rect(double w, double h, double round, double rotate = 0) {
    return radial(
        [=](double a) {
            const double c = std::abs(std::cos(a)), s = std::abs(std::sin(a));
            const double inf = std::numeric_limits<double>::infinity();
            return std::min(c > 0 ? w / c : inf, s > 0 ? h / s : inf);
        },
        round, rotate);
}

const QHash<QString, std::function<QVector<double>()>> &definitions() {
    static const QHash<QString, std::function<QVector<double>()>> defs = {
        {"cookie4", [] { return star(4, 0.72, 1, 0.3, 45); }},
        {"cookie6", [] { return star(6, 0.8, 1, 0.2); }},
        {"cookie9", [] { return star(9, 0.84, 1, 0.1); }},
        {"cookie12", [] { return star(12, 0.86, 1, 0.08); }},
        {"clover4", [] { return star(4, 0.36, 0.45, 0.25, 45); }},
        {"clover8", [] { return star(8, 0.62, 0.55, 0.12); }},
        {"square", [] { return rect(1, 1, 0.75, 0); }},
        {"triangle", [] { return polygon(3, 0.55); }},
        // Dither has no hexagon of its own: this is gem's hexagon stood on a
        // point and less rounded, so the two read as different shapes.
        {"hexagon", [] { return polygon(6, 0.3); }},
        {"gem", [] { return polygon(6, 0.5, 0); }},
    };
    return defs;
}

} // namespace

namespace Shapes {

QStringList names() {
    QStringList all = definitions().keys();
    all.sort();
    return all;
}

bool exists(const QString &name) { return definitions().contains(name); }

QVector<QPointF> points(const QString &name) {
    static QHash<QString, QVector<QPointF>> cache;
    if (const auto it = cache.constFind(name); it != cache.constEnd())
        return *it;
    const auto def = definitions().constFind(name);
    if (def == definitions().constEnd())
        return {};

    const QVector<double> r = (*def)();
    QVector<QPointF> pts(samples);
    double minX = std::numeric_limits<double>::max(), minY = minX;
    double maxX = std::numeric_limits<double>::lowest(), maxY = maxX;
    for (int i = 0; i < samples; ++i) {
        // Angles start at the top so all shapes line up for morphing.
        const double a = double(i) / samples * tau - M_PI / 2;
        pts[i] = QPointF(std::cos(a) * r[i], std::sin(a) * r[i]);
        minX = std::min(minX, pts[i].x());
        maxX = std::max(maxX, pts[i].x());
        minY = std::min(minY, pts[i].y());
        maxY = std::max(maxY, pts[i].y());
    }
    const double scale = 1 / std::max(maxX - minX, maxY - minY);
    const double ox = (1 - (maxX - minX) * scale) / 2;
    const double oy = (1 - (maxY - minY) * scale) / 2;
    for (QPointF &p : pts)
        p = QPointF((p.x() - minX) * scale + ox, (p.y() - minY) * scale + oy);
    cache.insert(name, pts);
    return pts;
}

QVector<QPointF> morph(const QVector<QPointF> &a, const QVector<QPointF> &b, qreal t) {
    if (a.size() != b.size())
        return a.isEmpty() ? b : a;
    const qreal u = std::clamp(t, 0.0, 1.0);
    QVector<QPointF> out(a.size());
    for (int i = 0; i < a.size(); ++i)
        out[i] = a[i] + (b[i] - a[i]) * u;
    return out;
}

} // namespace Shapes

ShapeItem::ShapeItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    // A shape is redrawn whenever it morphs or recolors, so every one of
    // those changes asks for a repaint.
    for (auto signal : {&ShapeItem::shapeChanged, &ShapeItem::morphToChanged, &ShapeItem::progressChanged,
                        &ShapeItem::colorChanged, &ShapeItem::borderColorChanged, &ShapeItem::borderWidthChanged})
        connect(this, signal, this, [this] { update(); });
}

void ShapeItem::check(const QString &name) const {
    if (!name.isEmpty() && !Shapes::exists(name))
        qWarning("SkyShape: \"%s\" isn't one of the approved shapes (%s)", qPrintable(name),
                 qPrintable(Shapes::names().join(", ")));
}

void ShapeItem::setShape(const QString &shape) {
    if (m_shape == shape)
        return;
    check(shape);
    m_shape = shape;
    emit shapeChanged();
}

void ShapeItem::setMorphTo(const QString &shape) {
    if (m_morphTo == shape)
        return;
    check(shape);
    m_morphTo = shape;
    emit morphToChanged();
}

void ShapeItem::setProgress(qreal progress) {
    if (qFuzzyCompare(m_progress, progress))
        return;
    m_progress = progress;
    emit progressChanged();
}

void ShapeItem::setColor(const QColor &color) {
    if (m_color == color)
        return;
    m_color = color;
    emit colorChanged();
}

void ShapeItem::setBorderColor(const QColor &color) {
    if (m_borderColor == color)
        return;
    m_borderColor = color;
    emit borderColorChanged();
}

void ShapeItem::setBorderWidth(qreal width) {
    if (qFuzzyCompare(m_borderWidth, width))
        return;
    m_borderWidth = width;
    emit borderWidthChanged();
}

QVector<QPointF> ShapeItem::outline() const {
    const QVector<QPointF> from = Shapes::points(m_shape);
    if (m_morphTo.isEmpty() || m_progress <= 0)
        return from;
    return Shapes::morph(from, Shapes::points(m_morphTo), m_progress);
}

QPolygonF ShapeItem::polygon() const {
    // Inset by half the border so the stroke stays inside the item.
    const qreal inset = m_borderWidth / 2;
    const qreal w = width() - 2 * inset, h = height() - 2 * inset;
    QPolygonF poly;
    for (const QPointF &p : outline())
        poly << QPointF(inset + p.x() * w, inset + p.y() * h);
    return poly;
}

void ShapeItem::paint(QPainter *painter) {
    const QPolygonF poly = polygon();
    if (poly.isEmpty())
        return;
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setBrush(m_color);
    painter->setPen(m_borderWidth > 0 && m_borderColor.alpha() > 0 ? QPen(m_borderColor, m_borderWidth) : Qt::NoPen);
    painter->drawPolygon(poly);
}

bool ShapeItem::contains(const QPointF &point) const {
    return polygon().containsPoint(point, Qt::OddEvenFill);
}

void registerSkyhandTypes() {
    static bool done = false;
    if (done)
        return;
    done = true;
    qmlRegisterType<ShapeItem>("Skyhand", 1, 0, "SkyShape");
    qmlRegisterType<DitherMask>("Skyhand", 1, 0, "DitherMask");
    qmlRegisterSingletonType<Dither>("Skyhand", 1, 0, "Dither", [](QQmlEngine *, QJSEngine *) -> QObject * {
        if (Dither *shared = Dither::shared()) {
            QJSEngine::setObjectOwnership(shared, QJSEngine::CppOwnership);
            return shared;
        }
        return new Dither;
    });
    qmlRegisterSingletonType(QUrl("qrc:/Sky.qml"), "Skyhand", 1, 0, "Sky");
    // Geist and Geist Mono, Dither's faces.
    Dither::loadFonts();
}
