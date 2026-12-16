#pragma once

#include <QColor>
#include <QFileSystemWatcher>
#include <QFont>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QQuickPaintedItem>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

class Settings;

// Skyhand's look comes from Dither (https://github.com/sifi11/dither-design):
// its colour roles, type scale, radii, springs and pixel layer, read from the
// vendored share/dither/dither.tokens.json, so updating Dither is copying
// that file. Flat and quiet: depth is one surface step and a 1px hairline,
// and wherever another system would blur or fade, Dither dithers.
//
// The palette and mode come from the settings. "system" follows the Omarchy
// theme's light or dark, or the desktop's colour scheme without Omarchy.
class Dither : public QObject {
    Q_OBJECT
    // The palette in use: slate, graphite, moss, dune, plum or harbor.
    Q_PROPERTY(QString palette READ palette NOTIFY changed)
    // The mode in use, never "system": light, soft, white, dark or black.
    Q_PROPERTY(QString mode READ mode NOTIFY changed)
    Q_PROPERTY(bool dark READ dark NOTIFY changed)
    // The colour roles of the palette in that mode: bg, surface, raised, high,
    // hairline, hairlineStrong, text, textSecondary, textTertiary, accent,
    // onAccent, accentWash, danger, positive.
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY changed)
    Q_PROPERTY(QStringList palettes READ palettes CONSTANT)
    // Each spring as SpringAnimation's {spring, damping}.
    Q_PROPERTY(QVariantMap springs READ springs CONSTANT)
    Q_PROPERTY(QVariantMap radius READ radius CONSTANT)
    // The state layer: how much of the content colour tints a hovered or
    // pressed control, and how faint disabled content is.
    Q_PROPERTY(QVariantMap state READ state CONSTANT)
    // The pixel layer's cell sizes, in logical pixels.
    Q_PROPERTY(QVariantMap cell READ cell CONSTANT)
    // How far each kind of control shrinks under the finger.
    Q_PROPERTY(QVariantMap pressScale READ pressScale CONSTANT)
    // Control sizes: chip, field, buttonCompact, iconButton.{s,m,l}.
    Q_PROPERTY(QVariantMap size READ size CONSTANT)

public:
    static constexpr const char *defaultPalette = "slate";

    // Without settings it shows the default palette, following the system.
    // Tests pass their own Omarchy state directory; an empty one ignores Omarchy.
    explicit Dither(Settings *settings = nullptr, const QString &tokensFile = ":/dither/dither.tokens.json",
                    const QString &omarchyCurrent = defaultOmarchyCurrent(), QObject *parent = nullptr);

    static QString defaultOmarchyCurrent();

    QString palette() const { return m_palette; }
    QString mode() const { return m_mode; }
    bool dark() const { return m_mode == "dark" || m_mode == "black"; }
    QVariantMap colors() const;
    QStringList palettes() const;
    QVariantMap springs() const { return m_springs; }
    QVariantMap radius() const;
    QVariantMap state() const { return m_tokens.value("state").toObject().toVariantMap(); }
    QVariantMap cell() const;
    QVariantMap pressScale() const;
    QVariantMap size() const { return m_tokens.value("size").toObject().toVariantMap(); }

    QColor color(const QString &role) const { return m_colors.value(role); }
    // A palette's accent in the current mode, for a swatch.
    Q_INVOKABLE QColor swatch(const QString &palette) const;
    // A style of the type scale: display, headline, title, body, bodyStrong,
    // small, button, overline, mono, monoSmall, monoLarge. Overlines come out
    // in capitals, and mono styles with tabular figures.
    Q_INVOKABLE QFont font(const QString &style) const;
    // `base` under a flat tint of `ink`: Dither's hover and press feedback.
    Q_INVOKABLE QColor tint(const QColor &base, const QColor &ink, qreal amount) const;

    // Every mode of a palette's colours, derived from its authored light and
    // dark the way Dither's build does it.
    static QHash<QString, QColor> modeColors(const QJsonObject &palette, const QString &mode);
    // A Compose spring (unit mass) as SpringAnimation's {spring, damping},
    // which Qt integrates in fixed 16 ms steps.
    static QVariantMap springAnimation(double dampingRatio, double stiffness);
    // The 8 × 8 Bayer index, 0..63, every effect is thresholded against.
    static int bayer(int x, int y);
    // Whether an Omarchy theme directory holds a light theme: its colors.toml
    // `mode`, a light.mode file, or a light background, as Omarchy decides.
    static bool omarchyLight(const QString &themeDirectory, bool *known = nullptr);

    // Loads the fonts once per process.
    static void loadFonts();
    // The copy QML's Dither singleton is, following the app's settings.
    // Without one, an engine makes its own with the defaults.
    static void share(Dither *dither);
    static Dither *shared();

signals:
    void changed();

private:
    void update();
    void watchOmarchy();
    bool systemDark() const;

    Settings *m_settings;
    QJsonObject m_tokens;
    QHash<QString, QJsonObject> m_palettes;
    QVariantMap m_springs;
    QString m_omarchyCurrent;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QString m_palette;
    QString m_mode;
    QHash<QString, QColor> m_colors;
};

// The pixel layer's mask: every cell carries its Bayer threshold as alpha, so
// MultiEffect's maskThresholdMin dissolves what it masks in the matrix's
// order, the way a 1-bit image builds up. Cells are whole device pixels.
class DitherMask : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(qreal cell READ cell WRITE setCell NOTIFY cellChanged)

public:
    explicit DitherMask(QQuickItem *parent = nullptr);

    qreal cell() const { return m_cell; }
    void setCell(qreal cell);
    void paint(QPainter *painter) override;

    // The 8 × 8 tile, `devicePixels` to a cell.
    static QImage tile(int devicePixels);

signals:
    void cellChanged();

private:
    qreal m_cell = 3;
};
