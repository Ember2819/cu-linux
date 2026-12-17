#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

// What the user picked in the settings drawer: which agent CLI drives Skyhand,
// which model it uses, where the agent works by default, and how Skyhand
// looks. Kept in ~/.config/skyhand/settings.json.
class Settings : public QObject {
    Q_OBJECT
    // "codex" or "opencode".
    Q_PROPERTY(QString backend READ backend WRITE setBackend NOTIFY changed)
    // Empty for the CLI's own default. OpenCode's are provider/model.
    Q_PROPERTY(QString model READ model WRITE setModel NOTIFY changed)
    // "agent-workspace": a desktop of its own on an agent workspace, so the
    // user keeps working. "screen": the user's own screen, pointer and all.
    Q_PROPERTY(QString workplace READ workplace WRITE setWorkplace NOTIFY changed)
    Q_PROPERTY(QString actionSpeed READ actionSpeed WRITE setActionSpeed NOTIFY changed)
    Q_PROPERTY(QString instructions READ instructions WRITE setInstructions NOTIFY changed)
    // Whether Skyhand looks for a new release once a day.
    Q_PROPERTY(bool checkUpdates READ checkUpdates WRITE setCheckUpdates NOTIFY changed)
    // "system", which follows the Omarchy theme's light or dark, or one of
    // Dither's modes: "light", "soft", "white", "dark" or "black".
    Q_PROPERTY(QString appearance READ appearance WRITE setAppearance NOTIFY changed)
    // One of Dither's palettes: slate, graphite, moss, dune, plum or harbor.
    Q_PROPERTY(QString palette READ palette WRITE setPalette NOTIFY changed)

public:
    explicit Settings(const QString &file = defaultFile(), QObject *parent = nullptr);

    static QString defaultFile();

    QString backend() const { return m_backend; }
    void setBackend(const QString &backend);
    QString model() const { return m_model; }
    void setModel(const QString &model);
    QString workplace() const { return m_workplace; }
    void setWorkplace(const QString &workplace);
    QString actionSpeed() const { return m_actionSpeed; }
    void setActionSpeed(const QString &value);
    QString instructions() const { return m_instructions; }
    void setInstructions(const QString &value);
    bool checkUpdates() const { return m_checkUpdates; }
    void setCheckUpdates(bool check);
    QString appearance() const { return m_appearance; }
    void setAppearance(const QString &appearance);
    QString palette() const { return m_palette; }
    void setPalette(const QString &palette);

    static QStringList appearances();
    static QStringList palettes();

signals:
    void changed();

private:
    void load();
    void save();

    QString m_file;
    QString m_backend = "codex";
    QString m_model;
    QString m_workplace = "agent-workspace";
    QString m_actionSpeed = "balanced";
    QString m_instructions;
    bool m_checkUpdates = true;
    QString m_appearance = "system";
    QString m_palette = "slate";
};
