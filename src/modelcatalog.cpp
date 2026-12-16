#include "modelcatalog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>

namespace {

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

// Comments go only outside strings.
QByteArray ModelCatalog::stripComments(const QByteArray &text) {
    QByteArray out;
    bool string = false;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (string) {
            out += c;
            if (c == '\\' && i + 1 < text.size())
                out += text[++i];
            else if (c == '"')
                string = false;
        } else if (c == '"') {
            string = true;
            out += c;
        } else if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {
            while (i < text.size() && text[i] != '\n')
                ++i;
            out += '\n';
        } else if (c == '/' && i + 1 < text.size() && text[i + 1] == '*') {
            const qsizetype end = text.indexOf("*/", i + 2);
            i = end < 0 ? text.size() : end + 1;
        } else {
            out += c;
        }
    }
    return out;
}

ModelCatalog::ModelCatalog(const QString &cacheFile, const QString &url, const QString &home, QObject *parent)
    : QObject(parent), m_cacheFile(cacheFile), m_url(url), m_home(home.isEmpty() ? QDir::homePath() : home) {
    loadCache();
    const QFileInfo cache(m_cacheFile);
    if (!cache.exists() || cache.lastModified().secsTo(QDateTime::currentDateTime()) > 24 * 3600)
        refresh();
}

QString ModelCatalog::defaultCacheFile() {
    QString cache = qEnvironmentVariable("XDG_CACHE_HOME");
    if (cache.isEmpty())
        cache = QDir::homePath() + "/.cache";
    return cache + "/skyhand/vision.json";
}

QHash<QString, bool> ModelCatalog::parseCatalog(const QByteArray &json) {
    QHash<QString, bool> vision;
    const QJsonObject providers = QJsonDocument::fromJson(json).object();
    for (auto provider = providers.begin(); provider != providers.end(); ++provider) {
        const QJsonObject models = provider.value().toObject().value("models").toObject();
        for (auto model = models.begin(); model != models.end(); ++model) {
            const QJsonArray input = model.value().toObject().value("modalities").toObject().value("input").toArray();
            vision.insert(provider.key() + "/" + model.key(), input.contains(QJsonValue("image")));
        }
    }
    return vision;
}

void ModelCatalog::loadCache() {
    const QJsonObject object = QJsonDocument::fromJson(readFile(m_cacheFile)).object();
    if (object.isEmpty())
        return;
    m_vision.clear();
    for (auto it = object.begin(); it != object.end(); ++it)
        m_vision.insert(it.key(), it.value().toBool());
    ++m_revision;
    emit changed();
}

void ModelCatalog::refresh() {
    if (m_url.isEmpty())
        return;
    QNetworkRequest request{QUrl(m_url)};
    request.setTransferTimeout(30000);
    QNetworkReply *reply = m_network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
            return;
        const QHash<QString, bool> vision = parseCatalog(reply->readAll());
        if (vision.isEmpty())
            return;
        QJsonObject compact;
        for (auto it = vision.begin(); it != vision.end(); ++it)
            compact.insert(it.key(), it.value());
        QDir().mkpath(QFileInfo(m_cacheFile).absolutePath());
        QSaveFile file(m_cacheFile);
        file.setDirectWriteFallback(false);
        if (file.open(QIODevice::WriteOnly)) {
            file.write(QJsonDocument(compact).toJson(QJsonDocument::Compact));
            file.commit();
        }
        loadCache();
    });
}

QString ModelCatalog::defaultModel(const QString &backend) const {
    if (backend == "codex") {
        // The top-level `model = "..."` of Codex's config.toml, before any table.
        QString codexHome = qEnvironmentVariable("CODEX_HOME");
        if (codexHome.isEmpty())
            codexHome = m_home + "/.codex";
        static const QRegularExpression line(R"(^\s*model\s*=\s*"([^"]+)\")");
        for (const QByteArray &raw : readFile(codexHome + "/config.toml").split('\n')) {
            const QString text = QString::fromUtf8(raw);
            if (text.trimmed().startsWith('['))
                break;
            if (const auto match = line.match(text); match.hasMatch())
                return match.captured(1);
        }
        return {};
    }
    if (backend == "claude") {
        // The top-level "model" of Claude Code's settings.json.
        QString claudeHome = qEnvironmentVariable("CLAUDE_CONFIG_DIR");
        if (claudeHome.isEmpty())
            claudeHome = m_home + "/.claude";
        return QJsonDocument::fromJson(readFile(claudeHome + "/settings.json")).object().value("model").toString();
    }
    if (backend == "opencode") {
        for (const char *name : {"opencode.json", "opencode.jsonc", "config.json"}) {
            const QJsonObject config =
                QJsonDocument::fromJson(stripComments(readFile(m_home + "/.config/opencode/" + QString::fromLatin1(name)))).object();
            if (const QString model = config.value("model").toString(); !model.isEmpty())
                return model;
        }
        // The model last used in OpenCode, which it starts with next time.
        const QJsonArray recent =
            QJsonDocument::fromJson(readFile(m_home + "/.local/state/opencode/model.json")).object().value("recent").toArray();
        const QJsonObject last = recent.first().toObject();
        if (!last.value("providerID").toString().isEmpty())
            return last.value("providerID").toString() + "/" + last.value("modelID").toString();
    }
    return {};
}

QString ModelCatalog::resolvedModel(const QString &backend, const QString &model) const {
    return model.trimmed().isEmpty() ? defaultModel(backend) : model.trimmed();
}

QString ModelCatalog::vision(const QString &backend, const QString &model) const {
    QString key = resolvedModel(backend, model);
    if (backend == "claude") {
        // Every Claude model takes images: the CLI's own default, its
        // aliases (opus, sonnet[1m]), and full ids all see.
        static const QRegularExpression suffix(R"(\[[^\]]*\]$)");
        static const QStringList aliases{"fable", "opus", "sonnet", "haiku", "default", "best"};
        const QString name = key.remove(suffix);
        if (name.isEmpty() || aliases.contains(name) || name.startsWith("claude-"))
            return "yes";
        // Anything else is another vendor's model, found as anthropic/<model>.
        key = "anthropic/" + (name.startsWith("anthropic/") ? name.mid(10) : name);
    }
    if (key.isEmpty())
        return "unknown";
    // Codex runs OpenAI's models; OpenCode's are provider/model already.
    if (backend == "codex" && !key.contains('/'))
        key = "openai/" + key;
    // A variant suffix (provider/model#high) isn't part of the model's name.
    key = key.section('#', 0, 0);
    const auto it = m_vision.constFind(key);
    if (it == m_vision.constEnd())
        return "unknown";
    return *it ? "yes" : "no";
}
