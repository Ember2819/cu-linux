#pragma once

#include <QObject>
#include <QString>

// What the user picked in the settings drawer: which agent CLI drives Skyhand,
// which model it uses, and where the agent works by default. Kept in
// ~/.config/skyhand/settings.json.
class Settings : public QObject {
    Q_OBJECT
    // "codex" or "opencode".
    Q_PROPERTY(QString backend READ backend WRITE setBackend NOTIFY changed)
    // Empty for the CLI's own default. OpenCode's are provider/model.
    Q_PROPERTY(QString model READ model WRITE setModel NOTIFY changed)
    // "agent-workspace": a desktop of its own on an agent workspace, so the
    // user keeps working. "screen": the user's own screen, pointer and all.
    Q_PROPERTY(QString workplace READ workplace WRITE setWorkplace NOTIFY changed)
    // Whether Skyhand looks for a new release once a day.
    Q_PROPERTY(bool checkUpdates READ checkUpdates WRITE setCheckUpdates NOTIFY changed)

public:
    explicit Settings(const QString &file = defaultFile(), QObject *parent = nullptr);

    static QString defaultFile();

    QString backend() const { return m_backend; }
    void setBackend(const QString &backend);
    QString model() const { return m_model; }
    void setModel(const QString &model);
    QString workplace() const { return m_workplace; }
    void setWorkplace(const QString &workplace);
    bool checkUpdates() const { return m_checkUpdates; }
    void setCheckUpdates(bool check);

signals:
    void changed();

private:
    void load();
    void save();

    QString m_file;
    QString m_backend = "codex";
    QString m_model;
    QString m_workplace = "agent-workspace";
    bool m_checkUpdates = true;
};
