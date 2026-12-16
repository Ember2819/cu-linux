#include "settings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

Settings::Settings(const QString &file, QObject *parent) : QObject(parent), m_file(file) { load(); }

QString Settings::defaultFile() {
    QString config = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (config.isEmpty())
        config = QDir::homePath() + "/.config";
    return config + "/skyhand/settings.json";
}

void Settings::setBackend(const QString &backend) {
    if (backend == m_backend || (backend != "codex" && backend != "opencode" && backend != "claude"))
        return;
    m_backend = backend;
    // Model names belong to one CLI; another's would only fail.
    m_model.clear();
    save();
    emit changed();
}

void Settings::setModel(const QString &model) {
    const QString trimmed = model.trimmed();
    if (trimmed == m_model)
        return;
    m_model = trimmed;
    save();
    emit changed();
}

void Settings::setWorkplace(const QString &workplace) {
    if (workplace == m_workplace || (workplace != "agent-workspace" && workplace != "screen"))
        return;
    m_workplace = workplace;
    save();
    emit changed();
}

void Settings::setCheckUpdates(bool check) {
    if (check == m_checkUpdates)
        return;
    m_checkUpdates = check;
    save();
    emit changed();
}

void Settings::load() {
    QFile file(m_file);
    if (m_file.isEmpty() || !file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    const QString backend = object.value("backend").toString();
    if (backend == "codex" || backend == "opencode" || backend == "claude")
        m_backend = backend;
    m_model = object.value("model").toString().trimmed();
    const QString workplace = object.value("workplace").toString();
    if (workplace == "agent-workspace" || workplace == "screen")
        m_workplace = workplace;
    m_checkUpdates = object.value("checkUpdates").toBool(true);
}

void Settings::save() {
    if (m_file.isEmpty())
        return;
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QSaveFile file(m_file);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(QJsonObject{{"backend", m_backend}, {"model", m_model}, {"workplace", m_workplace}, {"checkUpdates", m_checkUpdates}})
                   .toJson());
    file.commit();
}
