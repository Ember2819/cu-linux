#include "dither.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QPainter>
#include <QPointer>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QStyleHints>
#include <cmath>

#include "settings.h"

namespace {

QColor mix(const QColor &a, const QColor &b, double t) {
    auto channel = [t](int x, int y) { return int(std::lround(x + (y - x) * t)); };
    return QColor(channel(a.red(), b.red()), channel(a.green(), b.green()), channel(a.blue(), b.blue()));
}

QHash<QString, QColor> colorsOf(const QJsonObject &object) {
    QHash<QString, QColor> colors;
    for (auto it = object.begin(); it != object.end(); ++it)
        colors.insert(it.key(), QColor(it.value().toString()));
    return colors;
}

} // namespace

Dither::Dither(Settings *settings, const QString &tokensFile, const QString &omarchyCurrent, QObject *parent)
    : QObject(parent), m_settings(settings), m_omarchyCurrent(omarchyCurrent) {
    QFile file(tokensFile);
    if (file.open(QIODevice::ReadOnly))
        m_tokens = QJsonDocument::fromJson(file.readAll()).object();
    if (m_tokens.isEmpty())
        qWarning("skyhand: can't read Dither's tokens from %s", qPrintable(tokensFile));
    const QJsonObject palettes = m_tokens.value("color").toObject().value("palettes").toObject();
    for (auto it = palettes.begin(); it != palettes.end(); ++it)
        m_palettes.insert(it.key(), it.value().toObject());
    const QJsonObject springs = m_tokens.value("motion").toObject().value("springs").toObject();
    for (auto it = springs.begin(); it != springs.end(); ++it) {
        const QJsonObject spring = it.value().toObject();
        m_springs.insert(it.key(), springAnimation(spring.value("dampingRatio").toDouble(), spring.value("stiffness").toDouble()));
    }

    if (m_settings)
        connect(m_settings, &Settings::changed, this, &Dither::update);
    if (auto *hints = QGuiApplication::styleHints())
        connect(hints, &QStyleHints::colorSchemeChanged, this, &Dither::update);

    // An Omarchy theme switch rewrites the current theme's directory; a burst
    // of changes settles into one look.
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(120);
    connect(&m_debounce, &QTimer::timeout, this, [this] {
        watchOmarchy();
        update();
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_debounce, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_debounce, qOverload<>(&QTimer::start));
    watchOmarchy();
    update();
}

void Dither::watchOmarchy() {
    if (m_omarchyCurrent.isEmpty())
        return;
    // The theme's directory, which a switch replaces, and the files a switch
    // or an edit rewrites in place. A replaced path drops out of the watch,
    // so they're added again after every change.
    const QStringList paths{m_omarchyCurrent, m_omarchyCurrent + "/theme", m_omarchyCurrent + "/theme.generation",
                            m_omarchyCurrent + "/theme/colors.toml"};
    const QStringList watched = m_watcher.files() + m_watcher.directories();
    for (const QString &path : paths)
        if (!watched.contains(path) && QFileInfo::exists(path))
            m_watcher.addPath(path);
}

QString Dither::defaultOmarchyCurrent() {
    QString state = qEnvironmentVariable("XDG_STATE_HOME");
    if (state.isEmpty())
        state = QDir::homePath() + "/.local/state";
    // Older Omarchy kept the current theme under ~/.config.
    const QString current = state + "/omarchy/current";
    return QFileInfo::exists(current + "/theme") ? current : QDir::homePath() + "/.config/omarchy/current";
}

namespace {
QPointer<Dither> sharedDither;
}

void Dither::share(Dither *dither) { sharedDither = dither; }

Dither *Dither::shared() { return sharedDither; }

void Dither::loadFonts() {
    static bool done = false;
    if (done)
        return;
    done = true;
    QFontDatabase::addApplicationFont(":/fonts/Geist.ttf");
    QFontDatabase::addApplicationFont(":/fonts/GeistMono.ttf");
}

QHash<QString, QColor> Dither::modeColors(const QJsonObject &palette, const QString &mode) {
    const QHash<QString, QColor> light = colorsOf(palette.value("light").toObject());
    const QHash<QString, QColor> dark = colorsOf(palette.value("dark").toObject());
    if (mode == "dark")
        return dark;
    if (mode == "black") {
        // True black underneath: every surface steps down one level.
        QHash<QString, QColor> black = dark;
        black["bg"] = QColor("#000000");
        black["surface"] = dark.value("bg");
        black["raised"] = dark.value("surface");
        black["high"] = dark.value("raised");
        black["onAccent"] = QColor("#000000");
        return black;
    }
    if (mode == "white") {
        // On pure white nothing is lighter than bg, so surfaces step down in tone.
        QHash<QString, QColor> white = light;
        white["bg"] = QColor("#FFFFFF");
        white["raised"] = light.value("bg");
        white["onAccent"] = QColor("#FFFFFF");
        return white;
    }
    if (mode == "soft") {
        // Low glare: every surface steps down one level, and lines and meta
        // text firm up to match.
        QHash<QString, QColor> soft = light;
        soft["bg"] = light.value("high");
        soft["surface"] = light.value("bg");
        soft["raised"] = light.value("surface");
        soft["high"] = light.value("hairline");
        soft["hairline"] = light.value("hairlineStrong");
        soft["hairlineStrong"] = mix(light.value("hairlineStrong"), light.value("textTertiary"), 0.4);
        soft["textTertiary"] = mix(light.value("textTertiary"), light.value("textSecondary"), 0.5);
        soft["accentWash"] = mix(light.value("accentWash"), light.value("accent"), 0.12);
        return soft;
    }
    return light;
}

QVariantMap Dither::springAnimation(double dampingRatio, double stiffness) {
    // SpringAnimation adds spring * distance - damping * velocity to the
    // velocity every 16 ms step, so a stiffness k and a damping coefficient
    // 2ζ√k per second become these per step.
    const double step = 0.016;
    return {{"spring", step * stiffness}, {"damping", std::min(1.0, step * 2 * dampingRatio * std::sqrt(stiffness))}};
}

int Dither::bayer(int x, int y) {
    // Built as Dither builds it: each doubling multiplies the smaller matrix
    // by four and adds the quadrant (top left 0, top right 2, bottom left 3,
    // bottom right 1), so a coordinate's lowest bit weighs the most.
    static const int quadrant[4] = {0, 2, 3, 1};
    int index = 0;
    for (int bit = 0; bit < 3; ++bit)
        index += quadrant[((y >> bit) & 1) * 2 + ((x >> bit) & 1)] << (2 * (2 - bit));
    return index;
}

bool Dither::omarchyLight(const QString &themeDirectory, bool *known) {
    if (known)
        *known = false;
    QFile file(themeDirectory + "/colors.toml");
    if (!file.open(QIODevice::ReadOnly))
        return false;
    if (known)
        *known = true;
    static const QRegularExpression entry(R"re(^\s*([a-z_]+)\s*=\s*["']?(#[0-9a-fA-F]{6}|light|dark)["']?\s*(#.*)?$)re");
    QString mode;
    QColor background;
    while (!file.atEnd()) {
        const auto match = entry.match(QString::fromUtf8(file.readLine()).trimmed());
        if (!match.hasMatch())
            continue;
        const QString key = match.captured(1), value = match.captured(2);
        if ((key == "mode" || key == "theme_type") && mode.isEmpty() && !value.startsWith('#'))
            mode = value;
        else if ((key == "background" || (key == "bg" && !background.isValid())) && value.startsWith('#'))
            background = QColor(value);
    }
    if (mode.isEmpty() && QFileInfo::exists(themeDirectory + "/light.mode"))
        mode = "light";
    if (mode.isEmpty() && background.isValid())
        mode = background.red() + background.green() + background.blue() > 382 ? "light" : "dark";
    return mode == "light";
}

bool Dither::systemDark() const {
    if (!m_omarchyCurrent.isEmpty()) {
        bool known = false;
        const bool light = omarchyLight(m_omarchyCurrent + "/theme", &known);
        if (known)
            return !light;
    }
    const auto *hints = QGuiApplication::styleHints();
    return hints && hints->colorScheme() == Qt::ColorScheme::Dark;
}

void Dither::update() {
    QString palette = m_settings ? m_settings->palette() : QString();
    if (!m_palettes.contains(palette))
        palette = defaultPalette;
    QString mode = m_settings ? m_settings->appearance() : QString("system");
    if (mode == "system" || !Settings::appearances().contains(mode))
        mode = systemDark() ? "dark" : "light";
    if (palette == m_palette && mode == m_mode)
        return;
    m_palette = palette;
    m_mode = mode;
    m_colors = modeColors(m_palettes.value(palette), mode);
    emit changed();
}

QStringList Dither::palettes() const {
    // In Dither's own order, which JSON objects don't keep.
    QStringList palettes;
    for (const QString &palette : Settings::palettes())
        if (m_palettes.contains(palette))
            palettes << palette;
    return palettes;
}

QVariantMap Dither::colors() const {
    QVariantMap colors;
    for (auto it = m_colors.begin(); it != m_colors.end(); ++it)
        colors.insert(it.key(), it.value());
    return colors;
}

QVariantMap Dither::radius() const {
    QVariantMap radius = m_tokens.value("radius").toObject().toVariantMap();
    radius.remove("$description");
    return radius;
}

QVariantMap Dither::cell() const {
    return m_tokens.value("dither").toObject().value("cell").toObject().toVariantMap();
}

QVariantMap Dither::pressScale() const {
    return m_tokens.value("motion").toObject().value("pressScale").toObject().toVariantMap();
}

QColor Dither::swatch(const QString &palette) const {
    return modeColors(m_palettes.value(palette), m_mode).value("accent");
}

QFont Dither::font(const QString &style) const {
    const QJsonObject type = m_tokens.value("type").toObject();
    const QJsonObject spec = type.value("styles").toObject().value(style).toObject();
    const QString family = type.value("families").toObject().value(spec.value("family").toString("sans")).toString("Geist");
    QFont font(family);
    const int size = spec.value("size").toInt(15);
    font.setPixelSize(size);
    font.setWeight(QFont::Weight(std::clamp(spec.value("weight").toInt(400), 1, 1000)));
    // Tracking is in em.
    font.setLetterSpacing(QFont::AbsoluteSpacing, spec.value("tracking").toDouble() * size);
    if (spec.value("uppercase").toBool())
        font.setCapitalization(QFont::AllUppercase);
    // Numbers line up in columns.
    if (spec.value("family").toString() == "mono")
        font.setFeature("tnum", 1);
    return font;
}

QColor Dither::tint(const QColor &base, const QColor &ink, qreal amount) const {
    return mix(base, ink, std::clamp(amount, 0.0, 1.0));
}

DitherMask::DitherMask(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(false);
    setOpaquePainting(false);
}

void DitherMask::setCell(qreal cell) {
    if (qFuzzyCompare(cell, m_cell) || cell <= 0)
        return;
    m_cell = cell;
    update();
    emit cellChanged();
}

QImage DitherMask::tile(int devicePixels) {
    const int n = std::max(1, devicePixels);
    QImage image(8 * n, 8 * n, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < image.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            // The threshold of the cell, centred, as alpha.
            const int alpha = int(std::lround((Dither::bayer(x / n, y / n) + 0.5) / 64.0 * 255));
            line[x] = qRgba(alpha, alpha, alpha, alpha);
        }
    }
    return image;
}

void DitherMask::paint(QPainter *painter) {
    const qreal ratio = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    QImage cells = tile(int(std::lround(m_cell * ratio)));
    cells.setDevicePixelRatio(ratio);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, false);
    painter->fillRect(boundingRect(), QBrush(cells));
}
