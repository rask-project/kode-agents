#include "AgentRegistry.h"

#include "AgentConfig.h"

#include <Kode/Sdk/Http.h>

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QSettings>
#include <QStandardPaths>
#include <QSvgRenderer>
#include <QThreadPool>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

// The ACP's agent registry (docs/AGENTS.md, section 2).
constexpr auto kRegistryUrl = "https://cdn.agentclientprotocol.com/registry/v1/latest/registry.json";
// Seconds without an answer before a fetch fails.
constexpr double kTimeout{30};
// The plugin's setting (Kode's plugins/<id>/settings, as Plugin.setSetting's).
constexpr auto kConsentKey = "plugins/agents/settings/registryAccess";
// The icons' rendered size: the listing shows them at 28, twice that for
// the retina.
constexpr qint32 kIconSize{56};

QString pngOf(const QString &svgPath)
{
    QString path{svgPath};
    path.chop(4);
    return path + u".png"_s;
}

// The color as Qt's SVG parser takes it: it knows rgb(), not the #aarrggbb
// a themed color string carries.
QString svgColor(const QColor &color)
{
    return QStringLiteral("rgb(%1, %2, %3)").arg(color.red()).arg(color.green()).arg(color.blue());
}

} // namespace

AgentRegistry::AgentRegistry(QObject *parent)
    : QAbstractListModel{parent}
    , m_cacheDir{QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/plugins/agents"_s}
{}

int AgentRegistry::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant AgentRegistry::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size()) {
        return {};
    }
    const Row &row{m_rows.at(index.row())};
    switch (role) {
    case CustomRole:
        return row.custom;
    case TitleRole:
        return row.title;
    case DescriptionRole:
        return row.description;
    case AgentIdRole:
        return row.id;
    case IconUrlRole:
        return row.iconUrl;
    case StartableRole:
        return row.startable;
    default:
        return {};
    }
}

QHash<int, QByteArray> AgentRegistry::roleNames() const
{
    static const QHash<int, QByteArray> names{
        {CustomRole, "custom"},
        {TitleRole, "title"},
        {DescriptionRole, "description"},
        {AgentIdRole, "id"},
        {IconUrlRole, "iconUrl"},
        {StartableRole, "startable"},
    };
    return names;
}

QString AgentRegistry::consent() const
{
    return QSettings{}.value(kConsentKey).toString();
}

void AgentRegistry::load()
{
    if (m_fetching || consent() != u"allow"_s) {
        return;
    }
    if (!m_loaded && !readCache()) {
        fetch();
        return;
    }
    // Refreshed by itself once a day (A15: the binaries' versions); a failed refresh keeps the cache.
    constexpr qint64 day{qint64{24} * 60 * 60};
    if (QFileInfo{cacheFile()}.lastModified().secsTo(QDateTime::currentDateTime()) > day) {
        fetch();
    }
}

void AgentRegistry::fetchOnce()
{
    if (!m_fetching) {
        fetch();
    }
}

void AgentRegistry::setConsent(const QString &consent)
{
    QSettings{}.setValue(kConsentKey, consent);
    emit consentChanged();
    if (consent == u"allow"_s) {
        load();
    }
}

void AgentRegistry::fetch()
{
    m_fetching = true;
    m_error.clear();
    emit fetchingChanged();
    emit errorChanged();
    auto *reply = sdk::Http::send(sdk::HttpRequest{.url = QUrl{QString::fromLatin1(kRegistryUrl)}, .timeout = kTimeout})
                      .release();
    reply->setParent(this);
    connect(reply, &sdk::HttpReply::finished, this, &AgentRegistry::registryFetched);
}

void AgentRegistry::registryFetched()
{
    auto *reply = static_cast<sdk::HttpReply *>(sender());
    m_fetching = false;
    emit fetchingChanged();
    if (!reply->error().isEmpty() || reply->status() != 200) {
        fail(
            reply->error().isEmpty() ? tr("The registry could not be downloaded (HTTP %1).").arg(reply->status())
                                     : reply->error()
        );
        return;
    }
    const QByteArray body{reply->readAll()};
    QList<Agent> agents;
    if (!parseRegistry(body, agents)) {
        fail(tr("The registry could not be read."));
        return;
    }
    QDir{m_cacheDir}.mkpath(u"."_s);
    QFile file{cacheFile()};
    if (file.open(QIODevice::WriteOnly)) {
        file.write(body);
    }
    applyAgents(agents);
}

bool AgentRegistry::readCache()
{
    QFile file{cacheFile()};
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    QList<Agent> agents;
    if (!parseRegistry(file.readAll(), agents)) {
        return false;
    }
    return applyAgents(agents);
}

bool AgentRegistry::applyAgents(const QList<Agent> &agents)
{
    QList<Row> rows{
        Row{.title = u"<Custom>"_s,
            .description = tr("Manually specify an agent not listed in the registry."),
            .custom = true}
    };
    for (const Agent &agent : agents) {
        rows.append(
            Row{.id = agent.id,
                .title = agent.name + u" ("_s + agent.version + u")"_s,
                .description = agent.description,
                .iconUrl = agent.iconUrl,
                .startable = !agent.program.isEmpty() || downloads(agent)}
        );
    }
    beginResetModel();
    m_agents = agents;
    m_rows = std::move(rows);
    endResetModel();
    m_loaded = true;
    emit agentsChanged();
    return true;
}

QVariantMap AgentRegistry::templateOf(const QString &id) const
{
    const auto agent{std::ranges::find(m_agents, id, &Agent::id)};
    if (id.isEmpty() || agent == m_agents.end()) {
        return {};
    }
    const AgentConfig config{fromTemplate(*agent)};
    return {
        {u"id"_s, agent->id},
        {u"name"_s, agent->name},
        {u"iconUrl"_s, agent->iconUrl},
        {u"program"_s, agent->program},
        {u"arguments"_s, config.download ? splitArguments(config.arguments) : agent->arguments},
        {u"repository"_s, agent->repository},
        {u"download"_s, config.download},
        {u"environment"_s, config.environment},
    };
}

qint32 AgentRegistry::rowOf(const QString &id) const
{
    if (id.isEmpty()) {
        return 0;
    }
    const auto row{std::ranges::find(m_rows, id, &Row::id)};
    return row == m_rows.end() ? 0 : static_cast<qint32>(row - m_rows.begin());
}

void AgentRegistry::fail(const QString &error)
{
    m_error = error;
    emit errorChanged();
}

QString AgentRegistry::cacheFile() const
{
    return registryCacheFile();
}

QString AgentRegistry::svgFile(const QString &url, const QColor &color) const
{
    const QString key{url + u"\n"_s + svgColor(color)};
    const QString hash{QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex())};
    return m_cacheDir + u"/icons/"_s + hash + u".svg"_s;
}

QString AgentRegistry::iconPath(const QString &url, const QColor &color) const
{
    if (url.isEmpty()) {
        return {};
    }
    const QString path{pngOf(svgFile(url, color))};
    // A URL: Image resolves a bare path against the QML file's own URL.
    return QFileInfo{path}.exists() ? QUrl::fromLocalFile(path).toString() : QString{};
}

void AgentRegistry::renderIcon(const QString &svgPath)
{
    const QString pngPath{pngOf(svgPath)};
    QThreadPool::globalInstance()->start([this, svgPath, pngPath]() {
        QSvgRenderer renderer;
        if (!renderer.load(svgPath)) {
            return;
        }
        QImage image{kIconSize, kIconSize, QImage::Format_ARGB32_Premultiplied};
        image.fill(Qt::transparent);
        QPainter painter{&image};
        renderer.render(&painter, QRectF{0, 0, kIconSize, kIconSize});
        painter.end();
        // A half-written PNG would be read as broken: written aside, then
        // renamed over.
        QFile file{pngPath + u".part"_s};
        if (file.open(QIODevice::WriteOnly) && image.save(&file, "PNG")) {
            file.close();
            QFile::remove(pngPath);
            QFile::rename(pngPath + u".part"_s, pngPath);
        }
        QMetaObject::invokeMethod(
            this,
            [this]() {
                ++m_iconRevision;
                emit iconsChanged();
            },
            Qt::QueuedConnection
        );
    });
}

void AgentRegistry::requestIcon(const QString &url, const QColor &color)
{
    if (url.isEmpty() || !iconPath(url, color).isEmpty()) {
        return;
    }
    const QString svgPath{svgFile(url, color)};
    if (QFileInfo{svgPath}.exists()) {
        renderIcon(svgPath);
        return;
    }
    if (m_fetchingIcons.contains(svgPath)) {
        return;
    }
    m_fetchingIcons.insert(svgPath);
    auto *reply = sdk::Http::send(sdk::HttpRequest{.url = QUrl{url}, .timeout = kTimeout}).release();
    reply->setParent(this);
    connect(reply, &sdk::HttpReply::finished, this, [this, reply, svgPath, color]() {
        m_fetchingIcons.remove(svgPath);
        if (reply->error().isEmpty() && reply->status() == 200) {
            QByteArray svg{reply->readAll()};
            svg.replace("currentColor", svgColor(color).toUtf8());
            QDir{QFileInfo{svgPath}.absolutePath()}.mkpath(u"."_s);
            QFile file{svgPath};
            if (file.open(QIODevice::WriteOnly)) {
                file.write(svg);
                renderIcon(svgPath);
            }
        }
    });
}

} // namespace kode::plugins::agents