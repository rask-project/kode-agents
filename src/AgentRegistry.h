#pragma once

#include "Registry.h"

#include <QAbstractListModel>
#include <QColor>
#include <QSet>

#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode::plugins::agents
{

// The ACP's agent registry (docs/AGENTS.md, stage A0): fetched over HTTP
// after the user's consent (asked once, remembered in the plugin's
// settings), cached in the cache folder, and listed as a model — <Custom>
// first, then the registry's agents. An agent's icon is fetched when first
// listed and cached the same way, its currentColor replaced with the
// listing's; iconRevision moves when one arrives, so the listings read it
// again.
class AgentRegistry : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The remembered consent: empty (asked yet), "allow", "block".
    Q_PROPERTY(QString consent READ consent NOTIFY consentChanged)
    Q_PROPERTY(bool fetching READ isFetching NOTIFY fetchingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(qint32 agents READ agents NOTIFY agentsChanged)
    Q_PROPERTY(qint32 iconRevision READ iconRevision NOTIFY iconsChanged)
public:
    enum Role : quint16 {
        CustomRole = Qt::UserRole + 1,
        TitleRole,
        DescriptionRole,
        AgentIdRole,
        IconUrlRole,
        StartableRole,
    };

    explicit AgentRegistry(QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] QString consent() const;
    [[nodiscard]] bool isFetching() const noexcept { return m_fetching; }
    [[nodiscard]] QString error() const { return m_error; }
    [[nodiscard]] qint32 agents() const noexcept { return static_cast<qint32>(m_agents.size()); }
    [[nodiscard]] qint32 iconRevision() const noexcept { return m_iconRevision; }

    // Load: the cached registry when there is one, else a fetch — once the
    // consent is "allow"; again from the registry once the cache is a day old.
    // Without it nothing happens; the page asks.
    Q_INVOKABLE void load();
    // Fetch again, whatever the cache holds (consented or not).
    Q_INVOKABLE void fetchOnce();
    // Remember the consent ("allow": load; "block": nothing loads until
    // asked again).
    Q_INVOKABLE void setConsent(const QString &consent);
    // The PNG rendered from the cached SVG for `url`, empty until it is
    // there; `color` replaces the SVG's currentColor.
    [[nodiscard]] Q_INVOKABLE QString iconPath(const QString &url, const QColor &color) const;
    // Fetch the icon when not cached yet.
    Q_INVOKABLE void requestIcon(const QString &url, const QColor &color);
    // The registry's entry `id` as ConfiguredAgents.applyTemplate() takes it
    // (id, name, iconUrl, program, arguments, repository); empty when unknown.
    [[nodiscard]] Q_INVOKABLE QVariantMap templateOf(const QString &id) const;
    // The row listing `id`: <Custom>'s (0) for an empty or unknown one.
    [[nodiscard]] Q_INVOKABLE qint32 rowOf(const QString &id) const;

signals:
    void consentChanged();
    void fetchingChanged();
    void errorChanged();
    void agentsChanged();
    void iconsChanged();

private:
    struct Row {
        QString id;
        QString title;
        QString description;
        QString iconUrl;
        bool custom{false};
        bool startable{false};
    };

    void fetch();
    void registryFetched();
    bool readCache();
    bool applyAgents(const QList<Agent> &agents);
    void fail(const QString &error);
    [[nodiscard]] QString cacheFile() const;
    [[nodiscard]] QString svgFile(const QString &url, const QColor &color) const;
    // Renders the cached SVG into the PNG the listing shows, on a worker.
    void renderIcon(const QString &svgPath);

    QSet<QString> m_fetchingIcons;
    QList<Agent> m_agents;
    QList<Row> m_rows;
    QString m_error;
    QString m_cacheDir;
    qint32 m_iconRevision{0};
    bool m_fetching{false};
    bool m_loaded{false};
};

} // namespace kode::plugins::agents