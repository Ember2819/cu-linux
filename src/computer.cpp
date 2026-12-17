#include "computer.h"

#include <QBuffer>
#include <QtConcurrentRun>
#include <QFutureWatcher>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTimer>

#include <cmath>

QJsonObject toolText(const QString &text, bool error) {
    return QJsonObject{{"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", text}}}}, {"isError", error}};
}

namespace {

// Faint lines every 100 pixels, numbered along the top and left edges, give
// the model fixed marks to measure from, so it aims by counting from the
// nearest one instead of guessing across the whole screen.
void drawRulers(QImage *image, QPoint origin, int scale) {
    const int step = scale == 1 ? 100 : 50;
    const int firstX = (step - origin.x() % step) * scale;
    const int firstY = (step - origin.y() % step) * scale;
    QPainter painter(image);
    painter.setRenderHint(QPainter::Antialiasing, false);
    QPen line(QColor(255, 64, 180, 70));
    line.setWidth(1);
    painter.setPen(line);
    for (int x = firstX; x < image->width(); x += step * scale)
        painter.drawLine(x, 0, x, image->height());
    for (int y = firstY; y < image->height(); y += step * scale)
        painter.drawLine(0, y, image->width(), y);

    QFont font;
    font.setPixelSize(11);
    font.setBold(true);
    painter.setFont(font);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QFontMetrics metrics(font);
    auto label = [&](int x, int y, const QString &text, bool alongTop) {
        const int w = metrics.horizontalAdvance(text) + 6, h = metrics.height() + 2;
        const QRect box = alongTop ? QRect(x - w / 2, 1, w, h) : QRect(1, y - h / 2, w, h);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(110, 20, 80, 200));
        painter.drawRoundedRect(box, 4, 4);
        painter.setPen(Qt::white);
        painter.drawText(box, Qt::AlignCenter, text);
    };
    for (int x = firstX; x < image->width(); x += step * scale)
        label(x, 0, QString::number(origin.x() + x / scale), true);
    for (int y = firstY; y < image->height(); y += step * scale)
        label(0, y, QString::number(origin.y() + y / scale), false);
}

QJsonObject numberProperty(const QString &description) {
    return QJsonObject{{"type", "number"}, {"description", description}};
}

QJsonObject tool(const QString &name, const QString &description, const QJsonObject &properties,
                 const QStringList &required) {
    return QJsonObject{{"name", name},
                       {"description", description},
                       {"inputSchema", QJsonObject{{"type", "object"},
                                                   {"properties", properties},
                                                   {"required", QJsonArray::fromStringList(required)},
                                                   {"additionalProperties", false}}}};
}

// Return a crop in the same coordinate system as the full screenshot.
// Its ruler labels remain absolute so the next click never needs crop pixels.
QByteArray encodeFrame(const QByteArray &ppm, const QSize &size, const QRect &crop) {
    QImage image = QImage::fromData(ppm, "PPM");
    // A resized output invalidates the absolute pointer mapping. Never
    // stretch the changed desktop into the previous coordinate space.
    if (image.isNull() || (crop.isEmpty() && (qAbs(image.width() - size.width()) > 2 ||
                                              qAbs(image.height() - size.height()) > 2)))
        return {};
    const int zoom = crop.isEmpty() ? 1 : 2;
    if (!crop.isEmpty()) {
        const qreal sx = qreal(image.width()) / size.width(), sy = qreal(image.height()) / size.height();
        image = image.copy(QRectF(crop.x() * sx, crop.y() * sy, crop.width() * sx, crop.height() * sy).toRect());
    }
    const QSize target = crop.isEmpty() ? size : crop.size() * zoom;
    image = image.scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    drawRulers(&image, crop.topLeft(), zoom);
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "JPEG", 86))
        return {};
    return jpeg;
}

} // namespace

Computer::Computer(QObject *parent) : QObject(parent) {}

Computer::~Computer() { end(); }

QJsonArray Computer::tools() {
    const QString xy = "Absolute pixel coordinate in the full screenshot, even after zoom.";
    return QJsonArray{
        tool("screenshot", "See the screen. Coordinates for the other tools are pixels in the latest screenshot.", {},
             {}),
        tool("zoom", "Inspect fine print or small controls at 2x around a point. Rulers show full-screen coordinates.",
             {{"x", numberProperty(xy)}, {"y", numberProperty(xy)}}, {"x", "y"}),
        tool("highlight", "Point out a visible control with a short label on the user's screen without moving or clicking.",
             {{"x", numberProperty(xy)}, {"y", numberProperty(xy)},
              {"label", QJsonObject{{"type", "string"}, {"maxLength", 64}}}}, {"x", "y", "label"}),
        tool("wait", "Wait for a loading app or transition, then look again.",
             {{"ms", QJsonObject{{"type", "integer"}, {"minimum", 100}, {"maximum", 5000}}}}, {"ms"}),
        tool("move_mouse", "Move the pointer to a point, to hover over it.",
             {{"x", numberProperty(xy)}, {"y", numberProperty(xy)}}, {"x", "y"}),
        tool("left_click", "Move to a point and click it with the left button.",
             {{"x", numberProperty(xy)}, {"y", numberProperty(xy)}}, {"x", "y"}),
        tool("double_click", "Double-click a point with the left button.",
             {{"x", numberProperty(xy)}, {"y", numberProperty(xy)}}, {"x", "y"}),
        tool("scroll", "Scroll the pane under a point. Positive steps move down (or right), negative up (or left).",
             {{"x", numberProperty(xy)}, {"y", numberProperty(xy)},
              {"steps", QJsonObject{{"type", "integer"}, {"minimum", -20}, {"maximum", 20}}},
              {"horizontal", QJsonObject{{"type", "boolean"}}}}, {"x", "y", "steps"}),
        tool("key", "Press one key or shortcut, e.g. Enter, Escape, Tab, Ctrl+L, Ctrl+A, Ctrl+Shift+Z, Alt+Left.",
             {{"key", QJsonObject{{"type", "string"}}}}, {"key"}),
        tool("right_click", "Move to a point and click it with the right button, for a context menu.",
             {{"x", numberProperty(xy)}, {"y", numberProperty(xy)}}, {"x", "y"}),
        tool("drag", "Press the left button at one point, move to another, and let go.",
             {{"from_x", numberProperty(xy)},
              {"from_y", numberProperty(xy)},
              {"to_x", numberProperty(xy)},
              {"to_y", numberProperty(xy)}},
             {"from_x", "from_y", "to_x", "to_y"}),
        tool("type", "Type text into whatever has the keyboard. Click a field first. A newline presses Enter.",
             {{"text", QJsonObject{{"type", "string"}, {"description", "The text to type."}}},
              {"enter", QJsonObject{{"type", "boolean"}, {"description", "Press Enter after typing."}}}},
             {"text"}),
        tool("launch_app", "Open an app by the name it has in the app launcher (Firefox, Files, Calculator).",
             {{"name", QJsonObject{{"type", "string"}, {"description", "The app's name."}}}}, {"name"}),
    };
}

QString Computer::describe(const QString &tool, const QJsonObject &arguments) {
    if (tool == "screenshot")
        return tr("Looking at the screen");
    if (tool == "zoom")
        return tr("Zooming in");
    if (tool == "highlight")
        return tr("Highlighting");
    if (tool == "wait")
        return tr("Waiting");
    if (tool == "double_click")
        return tr("Double-clicking");
    if (tool == "scroll")
        return tr("Scrolling");
    if (tool == "key")
        return tr("Pressing %1").arg(arguments.value("key").toString().left(32));
    if (tool == "move_mouse")
        return tr("Pointing");
    if (tool == "left_click")
        return tr("Clicking");
    if (tool == "right_click")
        return tr("Right-clicking");
    if (tool == "drag")
        return tr("Dragging");
    if (tool == "type")
        return tr("Typing");
    if (tool == "launch_app")
        return tr("Opening %1").arg(arguments.value("name").toString().left(40));
    return tool;
}

QSize Computer::imageSize(const QSize &screen) {
    if (screen.isEmpty())
        return {};
    const double ratio = std::min({1.0, double(maxWidth) / screen.width(), 1600.0 / screen.height()});
    return QSize(std::max(1, qRound(screen.width() * ratio)), std::max(1, qRound(screen.height() * ratio)));
}

QPointF Computer::toGlobal(const QPointF &image) const {
    const QSize size = imageSize(m_screen.geometry.size());
    const qreal sx = qreal(m_screen.geometry.width()) / size.width();
    const qreal sy = qreal(m_screen.geometry.height()) / size.height();
    return QPointF(m_screen.geometry.x() + image.x() * sx, m_screen.geometry.y() + image.y() * sy);
}

bool Computer::begin(const Screen &screen, CursorView *view, QString *error, bool guide) {
    end();
    if (screen.geometry.isEmpty() || !screen.layout.contains(screen.geometry)) {
        *error = "Invalid screen geometry.";
        return false;
    }
    m_guide = guide;
    if (!guide && !m_pointer.connect(screen.display, error))
        return false;
    m_run = std::make_unique<QObject>();
    m_observed = false;
    m_focus.clear();
    m_screen = screen;
    m_view = view;
    m_position = QRectF(screen.geometry).center();
    m_cursorShown = false;
    m_active = true;
    return true;
}

void Computer::end() {
    m_run.reset();
    if (m_helper) {
        m_helper->kill();
        m_helper = nullptr;
    }
    if (m_animation)
        m_animation->stop();
    if (m_view && m_cursorShown)
        m_view->hide();
    m_cursorShown = false;
    m_view = nullptr;
    m_pointer.disconnect();
    m_active = false;
}

int Computer::delay(int balanced) const {
    if (m_speed == "fast")
        return qRound(balanced * 0.55);
    if (m_speed == "deliberate")
        return balanced * 2;
    return balanced;
}

bool Computer::guideTool(const QString &name) {
    return name == "screenshot" || name == "highlight" || name == "zoom" || name == "wait";
}

QStringList Computer::keyArguments(const QString &chord) {
    QStringList parts = chord.toLower().split('+');
    const QString key = parts.takeLast().trimmed();
    static const QHash<QString, QString> keys{
        {"enter", "Return"}, {"return", "Return"}, {"escape", "Escape"}, {"esc", "Escape"},
        {"tab", "Tab"}, {"space", "space"}, {"backspace", "BackSpace"}, {"delete", "Delete"},
        {"home", "Home"}, {"end", "End"}, {"pageup", "Page_Up"}, {"pagedown", "Page_Down"},
        {"up", "Up"}, {"down", "Down"}, {"left", "Left"}, {"right", "Right"}, {"minus", "minus"},
        {"plus", "plus"}, {"equal", "equal"}, {"slash", "slash"}, {"comma", "comma"}, {"period", "period"}};
    static const QRegularExpression simple("^(?:[a-z0-9]|f(?:[1-9]|1[0-2]))$");
    QString symbol = keys.value(key);
    if (simple.match(key).hasMatch())
        symbol = key.size() == 1 ? key : key.toUpper();
    if (symbol.isEmpty())
        return {};
    QStringList args;
    for (const QString &part : parts) {
        const QString mod = part.trimmed() == "control" ? "ctrl" : part.trimmed();
        if ((mod != "ctrl" && mod != "alt" && mod != "shift") || args.contains(mod))
            return {};
        args << "-M" << mod;
    }
    return args << "-k" << symbol;
}

bool Computer::point(const QJsonObject &arguments, const QString &x, const QString &y, QPointF *out,
                     QString *error) const {
    if (!arguments.value(x).isDouble() || !arguments.value(y).isDouble()) {
        *error = QString("%1 and %2 must be numbers").arg(x, y);
        return false;
    }
    const QPointF image(arguments.value(x).toDouble(), arguments.value(y).toDouble());
    const QSize size = imageSize(m_screen.geometry.size());
    if (image.x() < 0 || image.y() < 0 || image.x() >= size.width() || image.y() >= size.height()) {
        *error = QString("(%1, %2) is outside the %3×%4 screenshot")
                     .arg(image.x())
                     .arg(image.y())
                     .arg(size.width())
                     .arg(size.height());
        return false;
    }
    const QPointF global = toGlobal(image);
    *out = QPointF(std::min(global.x(), qreal(m_screen.geometry.right())),
                   std::min(global.y(), qreal(m_screen.geometry.bottom())));
    return true;
}

void Computer::call(const QString &tool, const QJsonObject &arguments, const Done &done) {
    if (!m_active) {
        done(toolText("Skyhand isn't running an agent right now.", true));
        return;
    }
    if (m_guide && !guideTool(tool))
        return done(toolText("Guide mode only permits observation and highlighting. Explain the next step.", true));
    if (!m_observed && tool != "screenshot" && tool != "wait" && tool != "launch_app")
        return done(toolText("Take a fresh screenshot before acting.", true));
    if (m_screen.isAgentDesktop() || guideTool(tool) || tool == "launch_app")
        return perform(tool, arguments, done);

    // Check immediately before starting input. Never replay a coordinate
    // or send keystrokes to a window that replaced the one we observed.
    focusedWindow([this, tool, arguments, done](const QString &focus) {
        const bool needsKeyboard = tool == "type" || tool == "key";
        if (focus != m_focus || (needsKeyboard && focus.isEmpty())) {
            m_observed = false;
            return done(toolText("Focus changed or is unknown. No input sent. Check the intended app again.", true));
        }
        perform(tool, arguments, done);
    });
}

void Computer::perform(const QString &tool, const QJsonObject &arguments, const Done &done) {
    emit acting(describe(tool, arguments));
    QString error;
    QPointF at, to;
    if (tool == "screenshot") {
        screenshot({}, done);
    } else if (tool == "wait") {
        const int ms = arguments.value("ms").toInt();
        if (ms < 100 || ms > 5000)
            return done(toolText("ms must be an integer from 100 to 5000.", true));
        QTimer::singleShot(ms, m_run.get(), [this, done] { screenshot("Waited.", done); });
    } else if (tool == "key") {
        const QStringList keys = keyArguments(arguments.value("key").toString());
        if (keys.isEmpty())
            return done(toolText("Use one key, optionally with Ctrl, Alt or Shift. Example: Ctrl+L.", true));
        keyboard(keys, {}, done);
    } else if (tool == "zoom" || tool == "highlight" || tool == "scroll") {
        if (!point(arguments, "x", "y", &at, &error))
            return done(toolText(error, true));
        if (tool == "highlight") {
            const QString label = arguments.value("label").toString().simplified().left(64);
            if (label.isEmpty() || m_screen.isAgentDesktop())
                return done(toolText("A highlight needs a label and the user's screen.", true));
            emit highlighted(at - m_screen.geometry.topLeft(), label);
            return done(toolText("Highlighted for the user. The real pointer and app have not changed."));
        }
        if (tool == "zoom") {
            const QSize size = imageSize(m_screen.geometry.size());
            QRect crop(QPoint(), size.boundedTo(QSize(480, 320)));
            crop.moveTo(qBound(0, int(arguments["x"].toDouble()) - crop.width() / 2, size.width() - crop.width()),
                        qBound(0, int(arguments["y"].toDouble()) - crop.height() / 2, size.height() - crop.height()));
            return screenshot({}, done, crop);
        }
        const int steps = arguments.value("steps").toInt();
        if (steps < -20 || steps > 20 || steps == 0 || (arguments.contains("horizontal") && !arguments["horizontal"].isBool()))
            return done(toolText("Use 1 to 20 steps in either direction and a boolean horizontal.", true));
        moveTo(at, 0, [this, steps, horizontal = arguments["horizontal"].toBool(), done] {
            m_pointer.scroll(steps, horizontal);
            afterAction("Scrolled.", 220, done);
        });
    } else if (tool == "move_mouse") {
        if (!point(arguments, "x", "y", &at, &error))
            return done(toolText(error, true));
        moveTo(at, 0, [this, done] { afterAction("Moved.", 150, done); });
    } else if (tool == "left_click" || tool == "right_click" || tool == "double_click") {
        if (!point(arguments, "x", "y", &at, &error))
            return done(toolText(error, true));
        click(tool == "right_click" ? VirtualPointer::right : VirtualPointer::left, at, tool == "double_click" ? 2 : 1, done);
    } else if (tool == "drag") {
        if (!point(arguments, "from_x", "from_y", &at, &error) || !point(arguments, "to_x", "to_y", &to, &error))
            return done(toolText(error, true));
        drag(at, to, done);
    } else if (tool == "type") {
        const QString text = arguments["text"].toString();
        if (!arguments["text"].isString() || text.contains(QChar::Null) || text.size() > 32000 ||
            (arguments.contains("enter") && !arguments["enter"].isBool()))
            return done(toolText("Use a text string up to 32000 characters and an optional boolean enter.", true));
        QByteArray input = text.toUtf8().replace("\r\n", "\n").replace('\r', '\n');
        if (arguments["enter"].toBool())
            input += '\n';
        if (input.isEmpty())
            return done(toolText("Provide text or set enter to true.", true));
        keyboard({"-"}, input, done);
    } else if (tool == "launch_app") {
        const QString name = arguments.value("name").toString().trimmed();
        if (name.isEmpty())
            return done(toolText("name must be an app's name", true));
        launch(name, done);
    } else {
        done(toolText("There's no tool called " + tool, true));
    }
}

void Computer::moveTo(const QPointF &to, int extraMs, const std::function<void()> &arrived) {
    if (m_view && !m_cursorShown) {
        m_view->show(m_position);
        m_cursorShown = true;
    }
    if (m_animation)
        m_animation->stop();
    // The pointer travels there in small steps rather than jumping, so the
    // fluffy cursor visibly crosses the screen and hovers react on the way.
    auto *animation = new QVariantAnimation(this);
    m_animation = animation;
    animation->setStartValue(m_position);
    animation->setEndValue(to);
    const qreal distance = QLineF(m_position, to).length();
    animation->setDuration(delay(int(std::clamp(50.0 + distance * 0.13, 60.0, 230.0)) + extraMs));
    animation->setEasingCurve(QEasingCurve::InOutCubic);
    connect(animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_position = value.toPointF();
        m_pointer.moveTo(m_position, m_screen.layout);
        if (m_view)
            m_view->move(m_position);
    });
    connect(animation, &QVariantAnimation::finished, this, [this, to, arrived] {
        m_position = to;
        m_pointer.moveTo(to, m_screen.layout);
        if (m_view)
            m_view->move(to);
        arrived();
    });
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

void Computer::click(unsigned button, const QPointF &at, int count, const Done &done) {
    moveTo(at, 0, [this, button, count, done] {
        QTimer::singleShot(18, m_run.get(), [this, button, count, done] { press(button, count, done); });
    });
}

void Computer::press(unsigned button, int count, const Done &done) {
    m_pointer.setButton(button, true);
    if (m_view)
        m_view->click();
    QTimer::singleShot(28, m_run.get(), [this, button, count, done] {
        m_pointer.setButton(button, false);
        if (count > 1)
            QTimer::singleShot(55, m_run.get(), [this, button, done] { press(button, 1, done); });
        else
            afterAction(button == VirtualPointer::left ? "Clicked." : "Right-clicked.", 185, done);
    });
}

void Computer::drag(const QPointF &from, const QPointF &to, const Done &done) {
    moveTo(from, 0, [this, to, done] {
        m_pointer.setButton(VirtualPointer::left, true);
        QTimer::singleShot(65, m_run.get(), [this, to, done] {
            moveTo(to, 240, [this, done] {
                QTimer::singleShot(60, m_run.get(), [this, done] {
                    m_pointer.setButton(VirtualPointer::left, false);
                    afterAction("Dragged.", 200, done);
                });
            });
        });
    });
}

// All helpers are asynchronous, bounded, and cancelled together on Stop.
QProcess *Computer::helper(const QString &program, const QStringList &args, int timeout,
                           const std::function<void(bool, QByteArray, QString)> &finished) {
    auto *process = new QProcess(this);
    m_helper = process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("WAYLAND_DISPLAY", m_screen.display);
    process->setProcessEnvironment(env);
    connect(process, &QProcess::finished, process, &QObject::deleteLater);
    connect(process, &QProcess::errorOccurred, process, [process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            process->deleteLater();
    });
    connect(process, &QProcess::errorOccurred, m_run.get(), [finished, program](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finished(false, {}, "Couldn't start " + program + ". Is it installed?");
    });
    connect(process, &QProcess::finished, m_run.get(), [process, program, finished](int code, QProcess::ExitStatus exit) {
        QString error = QString::fromUtf8(process->readAllStandardError()).trimmed();
        if (error.isEmpty())
            error = program + " failed or timed out.";
        finished(code == 0 && exit == QProcess::NormalExit, process->readAllStandardOutput(), error);
    });
    QTimer::singleShot(timeout, process, &QProcess::kill);
    process->start(program, args);
    return process;
}

void Computer::focusedWindow(const std::function<void(QString)> &ready) {
    if (m_screen.isAgentDesktop() || m_guide)
        return ready({});
    helper("hyprctl", {"activewindow", "-j"}, 1000, [ready](bool ok, QByteArray out, QString) {
        ready(ok ? QJsonDocument::fromJson(out).object().value("address").toString() : QString());
    });
}

void Computer::keyboard(const QStringList &args, const QByteArray &input, const Done &done) {
    // wtype accepts UTF-8 including newlines on stdin. A single keyboard
    // connection keeps multiline input ordered and avoids a process per line.
    // Allow clients to bind the virtual keyboard and consume the key-up
    // before it disappears. Without this, short chords can be lost.
    const QStringList sequence = QStringList{"-s", "35"} + args + QStringList{"-s", "35"};
    auto *process = helper("wtype", sequence, 15000, [this, done](bool ok, QByteArray, QString error) {
        if (!ok) {
            m_observed = false;
            return done(toolText("Keyboard input may be partial. Check before retrying. " + error, true));
        }
        afterAction("Keys sent.", 135, done);
    });
    if (!input.isEmpty())
        process->write(input);
    process->closeWriteChannel();
}

QStringList Computer::applicationDirs() {
    QStringList dirs;
    QString home = qEnvironmentVariable("XDG_DATA_HOME");
    if (home.isEmpty())
        home = QDir::homePath() + "/.local/share";
    dirs << home + "/applications";
    QString data = qEnvironmentVariable("XDG_DATA_DIRS");
    if (data.isEmpty())
        data = "/usr/local/share:/usr/share";
    for (const QString &dir : data.split(':', Qt::SkipEmptyParts))
        dirs << dir + "/applications";
    return dirs;
}

QString Computer::findApp(const QString &name, const QStringList &applicationDirs, QString *found) {
    const QString wanted = name.trimmed().toLower();
    if (wanted.isEmpty())
        return {};
    struct Entry {
        QString id, name, exec;
        bool terminal = false;
    };
    QList<Entry> entries;
    QSet<QString> seen;
    for (const QString &dir : applicationDirs) {
        QDirIterator it(dir, {"*.desktop"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            const QString id = QFileInfo(path).completeBaseName();
            // The first directory wins, as it does for the launcher.
            if (seen.contains(id))
                continue;
            seen.insert(id);
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                continue;
            Entry entry{id, {}, {}};
            bool main = false, hidden = false, application = true;
            for (const QByteArray &raw : file.readAll().split('\n')) {
                const QString line = QString::fromUtf8(raw).trimmed();
                if (line.startsWith('[')) {
                    main = line == "[Desktop Entry]";
                    continue;
                }
                if (!main)
                    continue;
                if (line.startsWith("Name="))
                    entry.name = line.mid(5);
                else if (line.startsWith("Exec="))
                    entry.exec = line.mid(5);
                else if (line == "Terminal=true")
                    entry.terminal = true;
                else if (line == "Hidden=true")
                    hidden = true;
                else if (line.startsWith("Type=") && line != "Type=Application")
                    application = false;
            }
            if (!hidden && application && !entry.exec.isEmpty())
                entries << entry;
        }
    }
    // Never launch whichever fuzzy match the filesystem happened to list
    // first. An exact desktop id can disambiguate apps sharing a name.
    const Entry *match = nullptr;
    for (int pass = 0; pass < 4 && !match; ++pass) {
        for (const Entry &entry : entries) {
            const QString lowerName = entry.name.toLower(), lowerId = entry.id.toLower();
            const bool hit = pass == 0   ? lowerId == wanted
                             : pass == 1 ? lowerName == wanted
                             : pass == 2 ? lowerName.startsWith(wanted)
                                         : lowerName.contains(wanted) || lowerId.contains(wanted);
            if (!hit)
                continue;
            if (match && match->exec != entry.exec)
                return {};
            match = &entry;
        }
    }
    if (!match)
        return {};
    static const QRegularExpression fieldCodes("%[fFuUdDnNickvm]");
    QString command = match->exec;
    command.remove(fieldCodes);
    command.replace("%%", "%");
    command = command.simplified();
    if (match->terminal)
        command = "xdg-terminal-exec " + command;
    if (found)
        *found = match->name;
    return command;
}

QString Computer::isolateBrowser(const QString &command, const QString &profiles) {
    const QString program = QFileInfo(command.section(' ', 0, 0)).fileName().toLower();
    static const QRegularExpression chromium("chrom|brave|helium|vivaldi|edge|opera|thorium");
    static const QRegularExpression firefox("firefox|librewolf|zen|waterfox|floorp");
    if (chromium.match(program).hasMatch()) {
        const QString profile = profiles + "/" + program;
        return command + QString(" --user-data-dir=\"%1\" --no-first-run --no-default-browser-check --ozone-platform=wayland").arg(profile);
    }
    if (firefox.match(program).hasMatch()) {
        const QString profile = profiles + "/" + program;
        QDir().mkpath(profile);
        // A new profile opens on welcome pages and notices the agent would
        // only have to click away first.
        QFile prefs(profile + "/user.js");
        if (!prefs.exists() && prefs.open(QIODevice::WriteOnly)) {
            prefs.write("// Written by Skyhand: no first-run pages for the agent's browser.\n"
                        "user_pref(\"browser.aboutwelcome.enabled\", false);\n"
                        "user_pref(\"browser.shell.checkDefaultBrowser\", false);\n"
                        "user_pref(\"browser.startup.homepage_override.mstone\", \"ignore\");\n"
                        "user_pref(\"startup.homepage_welcome_url\", \"\");\n"
                        "user_pref(\"startup.homepage_welcome_url.additional\", \"\");\n"
                        "user_pref(\"datareporting.policy.dataSubmissionPolicyBypassNotification\", true);\n"
                        "user_pref(\"toolkit.telemetry.reportingpolicy.firstRun\", false);\n"
                        "user_pref(\"trailhead.firstrun.didSeeAboutWelcome\", true);\n"
                        "user_pref(\"browser.tabs.warnOnClose\", false);\n"
                        "user_pref(\"sidebar.revamp\", false);\n");
        }
        return command + QString(" --no-remote --profile \"%1\"").arg(profile);
    }
    return command;
}

void Computer::launch(const QString &name, const Done &done) {
    QString found;
    QString command = findApp(name, applicationDirs(), &found);
    if (command.isEmpty()) {
        done(toolText(QString("No unique launcher entry for \"%1\". Use an installed app's display name.").arg(name),
                      true));
        return;
    }
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("WAYLAND_DISPLAY", m_screen.display);
    if (m_screen.isAgentDesktop()) {
        // Only Wayland apps can reach the agent desktop; an X11 one would land
        // on the user's screen, so it gets no X display at all.
        environment.remove("DISPLAY");
        environment.remove("XDG_ACTIVATION_TOKEN");
        environment.remove("DESKTOP_STARTUP_ID");
        QString data = qEnvironmentVariable("XDG_DATA_HOME");
        if (data.isEmpty())
            data = QDir::homePath() + "/.local/share";
        command = isolateBrowser(command, data + "/skyhand/browsers");
    }
    QProcess process;
    // Desktop entries contain an executable and arguments, not shell input.
    QStringList parts = QProcess::splitCommand(command);
    if (parts.isEmpty())
        return done(toolText("The launcher entry has no executable.", true));
    process.setProgram(parts.takeFirst());
    process.setArguments(parts);
    process.setProcessEnvironment(environment);
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    if (!process.startDetached()) {
        done(toolText("Couldn't start " + found, true));
        return;
    }
    afterAction(QString("Started %1. Check that its window is ready.").arg(found), 680, done);
}

void Computer::afterAction(const QString &note, int settleMs, const Done &done) {
    m_observed = false;
    QTimer::singleShot(delay(settleMs), m_run.get(), [this, note, done] { screenshot(note, done); });
}

void Computer::screenshot(const QString &note, const Done &done, const QRect &crop) {
    m_observed = false;
    focusedWindow([this, note, done, crop](const QString &address) {
        m_focus = address;
        capture(note, done, crop);
    });
}

void Computer::capture(const QString &note, const Done &done, const QRect &crop) {
    const QSize size = imageSize(m_screen.geometry.size());
    QStringList arguments{"-t", "ppm"};
    if (crop.isEmpty())
        arguments << "-s" << QString::number(qreal(size.width()) / m_screen.geometry.width(), 'f', 8);
    if (!m_screen.output.isEmpty())
        arguments << "-o" << m_screen.output;
    arguments << "-";
    helper("grim", arguments, 8000, [this, note, size, crop, done](bool ok, QByteArray ppm, QString error) {
        if (!ok)
            return done(toolText(note + " Screenshot failed. Check before repeating an action. " + error, true));
        auto *watcher = new QFutureWatcher<QByteArray>(m_run.get());
        connect(watcher, &QFutureWatcher<QByteArray>::finished, m_run.get(), [this, watcher, size, crop, note, done] {
            const QByteArray jpeg = watcher->result();
            watcher->deleteLater();
            if (jpeg.isEmpty())
                return done(toolText(note + " Invalid or resized screen. Pause and resume to remeasure it.", true));
            m_observed = true;
            QString text = QString("%1Full screen %2×%3. ").arg(note.isEmpty() ? QString() : note + " ")
                               .arg(size.width()).arg(size.height());
            if (crop.isEmpty())
                text += "Rulers every 100 px.";
            else
                text += QString("2x detail from (%1,%2) to (%3,%4). Use the absolute ruler labels every 50 px.")
                            .arg(crop.left()).arg(crop.top()).arg(crop.right()).arg(crop.bottom());
            if (m_cursorShown)
                text += QString(" Last pointer target (%1,%2).")
                            .arg(qRound((m_position.x() - m_screen.geometry.x()) * size.width() / m_screen.geometry.width()))
                            .arg(qRound((m_position.y() - m_screen.geometry.y()) * size.height() / m_screen.geometry.height()));
            done(QJsonObject{{"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", text}},
                                                    QJsonObject{{"type", "image"},
                                                                {"data", QString::fromLatin1(jpeg.toBase64())},
                                                                {"mimeType", "image/jpeg"}}}},
                             {"isError", false}});
        });
        watcher->setFuture(QtConcurrent::run(encodeFrame, std::move(ppm), size, crop));
    });
}
