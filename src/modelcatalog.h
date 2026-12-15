#pragma once

#include <QDateTime>
#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>

// Which models can see images. Skyhand drives the computer from screenshots,
// so it only runs with models that take image input. The answer comes from
// models.dev, the catalog OpenCode itself uses, cut down to provider/model ->
// vision and cached in ~/.cache/skyhand/vision.json for a day.
class ModelCatalog : public QObject {
    Q_OBJECT
    // Bumped whenever the catalog loads, so QML bindings ask again.
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    // Tests pass their own cache file and config locations, and no URL to stay
    // off the network.
    explicit ModelCatalog(const QString &cacheFile = defaultCacheFile(), const QString &url = "https://models.dev/api.json",
                          const QString &home = QString(), QObject *parent = nullptr);

    static QString defaultCacheFile();
    int revision() const { return m_revision; }

    // The model a CLI uses when Skyhand names none, from its own config.
    Q_INVOKABLE QString defaultModel(const QString &backend) const;
    // The model a run would use: the picked one, or the CLI's default.
    Q_INVOKABLE QString resolvedModel(const QString &backend, const QString &model) const;
    // "yes", "no", or "unknown" (not in the catalog, or none picked).
    Q_INVOKABLE QString vision(const QString &backend, const QString &model) const;

    // Turns models.dev's api.json into the compact provider/model -> vision map.
    static QHash<QString, bool> parseCatalog(const QByteArray &json);
    // JSON with // and /* */ comments (opencode.jsonc), without them.
    static QByteArray stripComments(const QByteArray &text);

    void refresh();

signals:
    void changed();

private:
    void loadCache();

    QString m_cacheFile;
    QString m_url;
    QString m_home;
    QHash<QString, bool> m_vision;
    int m_revision = 0;
    QNetworkAccessManager m_network;
};
