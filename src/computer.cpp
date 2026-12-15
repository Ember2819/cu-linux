#include "computer.h"

#include <QBuffer>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QJsonArray>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

#include <cmath>

QJsonObject toolText(const QString &text, bool error) {
    return QJsonObject{{"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", text}}}}, {"isError", error}};
}

namespace {

// Faint lines every 100 pixels, numbered along the top and left edges, give
// the model fixed marks to measure from, so it aims by counting from the
// nearest one instead of guessing across the whole screen.
void drawRulers(QImage *image) {
    QPainter painter(image);
    painter.setRenderHint(QPainter::Antialiasing, false);
    QPen line(QColor(255, 64, 180, 70));
    line.setWidth(1);
    painter.setPen(line);
    for (int x = 100; x < image->width(); x += 100)
        painter.drawLine(x, 0, x, image->height());
    for (int y = 100; y < image->height(); y += 100)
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
    for (int x = 100; x < image->width(); x += 100)
        label(x, 0, QString::number(x), true);
    for (int y = 100; y < image->height(); y += 100)
        label(0, y, QString::number(y), false);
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

// Moves feel like a hand: quicker over short hops, never instant, never slow.
int travelMs(qreal distance) { return int(std::clamp(180.0 + distance * 0.45, 220.0, 700.0)); }

} // namespace

Computer::Computer(QObject *parent) : QObject(parent) {}

Computer::~Computer() { end(); }

QJsonArray Computer::tools() {
    const QString xy = "Pixels in the latest screenshot.";
    return QJsonArray{
        tool("screenshot", "See the screen. Coordinates for the other tools are pixels in the latest screenshot.", {},
             {}),
        tool("move_mouse", "Move the pointer to a point, to hover over it.",
             {{"x", numberProperty(xy)}, {"y", numberProperty(xy)}}, {"x", "y"}),
        tool("left_click", "Move to a point and click it with the left button.",
             {{"x", numberProperty(xy)}, {"y", numberProperty(xy)}}, {"x", "y"}),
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
    if (screen.width() <= maxWidth)
        return screen;
    return QSize(maxWidth, int(std::lround(screen.height() * double(maxWidth) / screen.width())));
}

QPointF Computer::toGlobal(const QPointF &image) const {
    const QSize size = imageSize(m_screen.geometry.size());
    const qreal sx = qreal(m_screen.geometry.width()) / size.width();
    const qreal sy = qreal(m_screen.geometry.height()) / size.height();
    return QPointF(m_screen.geometry.x() + image.x() * sx, m_screen.geometry.y() + image.y() * sy);
}

bool Computer::begin(const Screen &screen, CursorView *view, QString *error) {
    end();
    if (!m_pointer.connect(screen.display, error))
        return false;
    m_screen = screen;
    m_view = view;
    m_position = QRectF(screen.geometry).center();
    m_cursorShown = false;
    m_active = true;
    return true;
}

void Computer::end() {
    if (m_animation)
        m_animation->stop();
    if (m_view && m_cursorShown)
        m_view->hide();
    m_cursorShown = false;
    m_view = nullptr;
    m_pointer.disconnect();
    m_active = false;
}

QHash<QString, QString> Computer::environment() const {
    QHash<QString, QString> env{{"WAYLAND_DISPLAY", m_screen.display}};
    return env;
}

bool Computer::point(const QJsonObject &arguments, const QString &x, const QString &y, QPointF *out,
                     QString *error) const {
    if (!arguments.value(x).isDouble() || !arguments.value(y).isDouble()) {
        *error = QString("%1 and %2 must be numbers").arg(x, y);
        return false;
    }
    const QPointF image(arguments.value(x).toDouble(), arguments.value(y).toDouble());
    const QSize size = imageSize(m_screen.geometry.size());
    if (image.x() < 0 || image.y() < 0 || image.x() > size.width() || image.y() > size.height()) {
        *error = QString("(%1, %2) is outside the %3×%4 screenshot")
                     .arg(image.x())
                     .arg(image.y())
                     .arg(size.width())
                     .arg(size.height());
        return false;
    }
    *out = toGlobal(image);
    return true;
}

void Computer::call(const QString &tool, const QJsonObject &arguments, const Done &done) {
    if (!m_active) {
        done(toolText("Skyhand isn't running an agent right now.", true));
        return;
    }
    emit acting(describe(tool, arguments));
    QString error;
    QPointF at, to;
    if (tool == "screenshot") {
        screenshot({}, done);
    } else if (tool == "move_mouse") {
        if (!point(arguments, "x", "y", &at, &error))
            return done(toolText(error, true));
        moveTo(at, 0, [this, done] { afterAction("Moved.", 150, done); });
    } else if (tool == "left_click" || tool == "right_click") {
        if (!point(arguments, "x", "y", &at, &error))
            return done(toolText(error, true));
        click(tool == "left_click" ? VirtualPointer::left : VirtualPointer::right, at, done);
    } else if (tool == "drag") {
        if (!point(arguments, "from_x", "from_y", &at, &error) || !point(arguments, "to_x", "to_y", &to, &error))
            return done(toolText(error, true));
        drag(at, to, done);
    } else if (tool == "type") {
        if (!arguments.value("text").isString())
            return done(toolText("text must be a string", true));
        typeText(arguments.value("text").toString(), arguments.value("enter").toBool(), done);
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
    animation->setDuration(travelMs(QLineF(m_position, to).length()) + extraMs);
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

void Computer::click(unsigned button, const QPointF &at, const Done &done) {
    moveTo(at, 0, [this, button, done] {
        // A beat on arrival, so whatever is under the pointer sees it hover.
        QTimer::singleShot(60, this, [this, button, done] {
            m_pointer.setButton(button, true);
            if (m_view)
                m_view->click();
            QTimer::singleShot(50, this, [this, button, done] {
                m_pointer.setButton(button, false);
                afterAction(button == VirtualPointer::left ? "Clicked." : "Right-clicked.", 450, done);
            });
        });
    });
}

void Computer::drag(const QPointF &from, const QPointF &to, const Done &done) {
    moveTo(from, 0, [this, to, done] {
        m_pointer.setButton(VirtualPointer::left, true);
        QTimer::singleShot(80, this, [this, to, done] {
            // Slower than a plain move, so what's dragged keeps up.
            moveTo(to, 300, [this, done] {
                QTimer::singleShot(80, this, [this, done] {
                    m_pointer.setButton(VirtualPointer::left, false);
                    afterAction("Dragged.", 400, done);
                });
            });
        });
    });
}

void Computer::typeText(const QString &text, bool enter, const Done &done) {
    // wtype reads the text from stdin, so text that starts with a dash isn't
    // taken for an option; each newline becomes a press of Enter.
    QStringList pieces = text.split('\n');
    struct Step {
        QStringList arguments;
        QByteArray input;
    };
    QList<Step> steps;
    for (int i = 0; i < pieces.size(); ++i) {
        if (!pieces[i].isEmpty())
            steps << Step{{"-"}, pieces[i].toUtf8()};
        if (i + 1 < pieces.size())
            steps << Step{{"-k", "Return"}, {}};
    }
    if (enter)
        steps << Step{{"-k", "Return"}, {}};

    auto next = std::make_shared<std::function<void(int)>>();
    *next = [this, steps, done, next](int index) {
        if (index >= steps.size()) {
            afterAction("Typed.", 300, done);
            return;
        }
        auto *process = new QProcess(this);
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert("WAYLAND_DISPLAY", m_screen.display);
        process->setProcessEnvironment(environment);
        connect(process, &QProcess::errorOccurred, this, [process, done](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                done(toolText("Typing needs wtype, which isn't installed.", true));
                process->deleteLater();
            }
        });
        connect(process, &QProcess::finished, this, [process, done, next, index](int code) {
            process->deleteLater();
            if (code != 0)
                done(toolText("Typing failed: " + QString::fromUtf8(process->readAllStandardError()).trimmed(), true));
            else
                (*next)(index + 1);
        });
        process->start("wtype", steps[index].arguments);
        process->write(steps[index].input);
        process->closeWriteChannel();
    };
    (*next)(0);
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
    // An exact name or id first, then a name that starts with it, then one
    // that contains it.
    const Entry *match = nullptr;
    for (int pass = 0; pass < 3 && !match; ++pass) {
        for (const Entry &entry : entries) {
            const QString lowerName = entry.name.toLower(), lowerId = entry.id.toLower();
            const bool hit = pass == 0   ? lowerName == wanted || lowerId == wanted
                             : pass == 1 ? lowerName.startsWith(wanted)
                                         : lowerName.contains(wanted) || lowerId.contains(wanted);
            if (hit) {
                match = &entry;
                break;
            }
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
        // A command on PATH works too.
        const QString program = name.section(' ', 0, 0);
        if (QStandardPaths::findExecutable(program).isEmpty()) {
            done(toolText(QString("There's no app called \"%1\". Use the name it has in the app launcher.").arg(name),
                          true));
            return;
        }
        command = name;
        found = name;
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
    process.setProgram("sh");
    process.setArguments({"-c", "exec " + command});
    process.setProcessEnvironment(environment);
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    if (!process.startDetached()) {
        done(toolText("Couldn't start " + found, true));
        return;
    }
    // Apps take a moment to put up a window.
    afterAction(QString("Opened %1.").arg(found), 1800, done);
}

void Computer::afterAction(const QString &note, int settleMs, const Done &done) {
    QTimer::singleShot(settleMs, this, [this, note, done] { screenshot(note, done); });
}

void Computer::screenshot(const QString &note, const Done &done) {
    auto *process = new QProcess(this);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("WAYLAND_DISPLAY", m_screen.display);
    process->setProcessEnvironment(environment);
    QStringList arguments{"-t", "ppm"};
    if (!m_screen.output.isEmpty())
        arguments << "-o" << m_screen.output;
    arguments << "-";
    connect(process, &QProcess::errorOccurred, this, [process, done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            done(toolText("Screenshots need grim, which isn't installed.", true));
            process->deleteLater();
        }
    });
    // grim waits on the compositor for a frame; one that never comes would
    // hold the agent forever.
    auto *timeout = new QTimer(process);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, process, [process] { process->kill(); });
    timeout->start(8000);
    connect(process, &QProcess::finished, this, [this, process, note, done](int code) {
        process->deleteLater();
        QImage image;
        if (code != 0 || !image.loadFromData(process->readAllStandardOutput(), "PPM")) {
            done(toolText("Couldn't take a screenshot: " + QString::fromUtf8(process->readAllStandardError()).trimmed(),
                          true));
            return;
        }
        const QSize size = imageSize(m_screen.geometry.size());
        image = image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                    .convertToFormat(QImage::Format_RGB32);
        drawRulers(&image);
        QByteArray jpeg;
        QBuffer buffer(&jpeg);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "JPEG", 82);

        // Also on disk, for an agent whose CLI hands images over as files.
        const QString file = Desktops::runtimeDirectory() + "/screenshot.jpg";
        QDir().mkpath(QFileInfo(file).absolutePath());
        QFile out(file);
        if (out.open(QIODevice::WriteOnly))
            out.write(jpeg);

        const QString text = QString("%1Screen %2×%3, with lines every 100 pixels. Pointer at (%4, %5). Also saved "
                                     "to %6.")
                                 .arg(note.isEmpty() ? QString() : note + " ")
                                 .arg(size.width())
                                 .arg(size.height())
                                 .arg(qRound((m_position.x() - m_screen.geometry.x()) * size.width() / m_screen.geometry.width()))
                                 .arg(qRound((m_position.y() - m_screen.geometry.y()) * size.height() / m_screen.geometry.height()))
                                 .arg(file);
        done(QJsonObject{{"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", text}},
                                                QJsonObject{{"type", "image"},
                                                            {"data", QString::fromLatin1(jpeg.toBase64())},
                                                            {"mimeType", "image/jpeg"}}}},
                         {"isError", false}});
    });
    process->start("grim", arguments);
}
