#pragma once

#include <QColor>
#include <QPointF>
#include <QQuickPaintedItem>
#include <QStringList>
#include <QVector>

// The expressive shape set Skyhand draws with: soft polygons in the spirit of
// Material 3's shape library, ported from Dither's web/src/core/shapes.js
// (https://github.com/sifi11/dither-design, MIT). Only the approved shapes are
// here: the cookies, the clovers, square, triangle, hexagon and gem. Bursts,
// flowers, sunny, pentagon, pill and circle are left out on purpose.
//
// Every shape is a radius r(θ) sampled at the same angles and fitted to the
// unit square, so any two shapes morph into each other point for point.
namespace Shapes {

constexpr int samples = 180;

QStringList names();
bool exists(const QString &name);

// The shape's outline in the unit square, starting at the top and going
// clockwise. An unknown name gives an empty outline.
QVector<QPointF> points(const QString &name);

// The outline part-way (t in 0..1) from a to b.
QVector<QPointF> morph(const QVector<QPointF> &a, const QVector<QPointF> &b, qreal t);

} // namespace Shapes

// A filled shape from the set, morphing to a second one as progress goes from
// 0 to 1. It hit-tests its own outline, so as a containmentMask it makes a
// button answer only inside its shape.
class ShapeItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString shape READ shape WRITE setShape NOTIFY shapeChanged)
    Q_PROPERTY(QString morphTo READ morphTo WRITE setMorphTo NOTIFY morphToChanged)
    Q_PROPERTY(qreal progress READ progress WRITE setProgress NOTIFY progressChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
    Q_PROPERTY(QColor borderColor READ borderColor WRITE setBorderColor NOTIFY borderColorChanged)
    Q_PROPERTY(qreal borderWidth READ borderWidth WRITE setBorderWidth NOTIFY borderWidthChanged)

public:
    explicit ShapeItem(QQuickItem *parent = nullptr);

    QString shape() const { return m_shape; }
    void setShape(const QString &shape);
    QString morphTo() const { return m_morphTo; }
    void setMorphTo(const QString &shape);
    qreal progress() const { return m_progress; }
    void setProgress(qreal progress);
    QColor color() const { return m_color; }
    void setColor(const QColor &color);
    QColor borderColor() const { return m_borderColor; }
    void setBorderColor(const QColor &color);
    qreal borderWidth() const { return m_borderWidth; }
    void setBorderWidth(qreal width);

    void paint(QPainter *painter) override;
    bool contains(const QPointF &point) const override;

signals:
    void shapeChanged();
    void morphToChanged();
    void progressChanged();
    void colorChanged();
    void borderColorChanged();
    void borderWidthChanged();

private:
    QVector<QPointF> outline() const;
    QPolygonF polygon() const;
    void check(const QString &name) const;

    QString m_shape = "cookie9";
    QString m_morphTo;
    qreal m_progress = 0;
    QColor m_color = Qt::white;
    QColor m_borderColor = Qt::transparent;
    qreal m_borderWidth = 0;
};

// Registers SkyShape and the Sky singleton under `import Skyhand`, and loads
// the bundled font. The app and the tests call it before loading Main.qml.
void registerSkyhandTypes();
