#include "McpServerList.h"

#include "AgentConfig.h"

#include <Kode/Sdk/Secrets.h>

#include <QSettings>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

constexpr auto kPlugin = "agents";

QString detailOf(const McpServer &server)
{
    if (server.type != u"stdio"_s) {
        return server.url;
    }
    return server.arguments.isEmpty() ? server.command : server.command + u" "_s + server.arguments;
}

} // namespace

McpServerList::McpServerList(QObject *parent) : QAbstractListModel{parent}, m_servers{stored()} {}

QList<McpServer> McpServerList::stored()
{
    return mcpServersFromJson(QSettings{}.value(QString::fromLatin1(mcpServersKey)).toString());
}

QString McpServerList::secret(const QString &key)
{
    return sdk::Secrets::read(QString::fromLatin1(kPlugin), key).value_or(QString{});
}

int McpServerList::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_servers.size());
}

QVariant McpServerList::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_servers.size()) {
        return {};
    }
    const McpServer &server{m_servers.at(index.row())};
    switch (role) {
    case NameRole:
        return server.name;
    case TypeRole:
        return server.type;
    case DetailRole:
        return detailOf(server);
    case AgentsRole:
        return server.agents.isEmpty() ? tr("All agents") : server.agents.join(u", "_s);
    default:
        return {};
    }
}

QHash<int, QByteArray> McpServerList::roleNames() const
{
    static const QHash<int, QByteArray> names{
        {NameRole, "name"},
        {TypeRole, "type"},
        {DetailRole, "summary"},
        {AgentsRole, "agents"},
    };
    return names;
}

QVariantList McpServerList::headers() const
{
    QVariantList headers;
    for (const DraftHeader &draft : m_headers) {
        headers.append(QVariantMap{
            {u"name"_s, draft.header.name},
            {u"value"_s, draft.header.value},
            {u"secret"_s, draft.header.secret},
            {u"stored"_s, draft.stored},
        });
    }
    return headers;
}

bool McpServerList::isSavable() const
{
    const QString name{m_draft.name.trimmed()};
    const bool taken{std::ranges::any_of(m_servers, [this, &name](const McpServer &server) {
        return server.name == name && (m_editedRow < 0 || &server != &m_servers.at(m_editedRow));
    })};
    // For some agents, none chosen.
    if (name.isEmpty() || taken || m_draft.agents == QStringList{QString{}}) {
        return false;
    }
    return m_draft.type == u"stdio"_s ? !m_draft.command.trimmed().isEmpty() : !m_draft.url.trimmed().isEmpty();
}

void McpServerList::setName(const QString &name)
{
    if (m_draft.name != name) {
        m_draft.name = name;
        emit draftChanged();
    }
}

void McpServerList::setType(const QString &type)
{
    if (m_draft.type != type) {
        m_draft.type = type;
        emit draftChanged();
    }
}

void McpServerList::setCommand(const QString &command)
{
    if (m_draft.command != command) {
        m_draft.command = command;
        emit draftChanged();
    }
}

void McpServerList::setArguments(const QString &arguments)
{
    if (m_draft.arguments != arguments) {
        m_draft.arguments = arguments;
        emit draftChanged();
    }
}

void McpServerList::setUrl(const QString &url)
{
    if (m_draft.url != url) {
        m_draft.url = url;
        emit draftChanged();
    }
}

void McpServerList::add()
{
    startEditing(-1, McpServer{});
}

void McpServerList::edit(qint32 row)
{
    if (row >= 0 && row < m_servers.size()) {
        startEditing(row, m_servers.at(row));
    }
}

void McpServerList::setCommandFile(const QUrl &file)
{
    setCommand(file.toLocalFile());
}

void McpServerList::setEnvironmentText(const QString &lines)
{
    QStringList environment;
    for (const QString &line : lines.split(u'\n')) {
        if (!line.trimmed().isEmpty()) {
            environment.append(line.trimmed());
        }
    }
    m_draft.environment = environment;
    emit draftChanged();
}

void McpServerList::setForAllAgents(bool all)
{
    if (all == m_draft.agents.isEmpty()) {
        return;
    }
    // Some: none chosen yet would mean all again, so none is not offered: the user unticks.
    m_draft.agents = all ? QStringList{} : QStringList{QString{}};
    emit draftChanged();
}

QStringList McpServerList::agentNames() const
{
    QStringList names;
    std::ranges::transform(
        agentsFromJson(QSettings{}.value(QString::fromLatin1(agentsKey)).toString()),
        std::back_inserter(names),
        &AgentConfig::name
    );
    return names;
}

void McpServerList::setForAgent(const QString &agent, bool on)
{
    QStringList agents{m_draft.agents.isEmpty() ? agentNames() : m_draft.agents};
    agents.removeAll(QString{});
    agents.removeAll(agent);
    if (on) {
        agents.append(agent);
    }
    m_draft.agents = agents.isEmpty() ? QStringList{QString{}} : agents;
    emit draftChanged();
}

void McpServerList::addHeader()
{
    m_headers.append(DraftHeader{});
    emit draftChanged();
}

void McpServerList::setHeader(qint32 index, const QString &name, const QString &value, bool secret)
{
    if (index < 0 || index >= m_headers.size()) {
        return;
    }
    DraftHeader &draft{m_headers[index]};
    if (draft.header.secret != secret) {
        draft.stored = false;
    }
    draft.header = {.name = name, .value = value, .secret = secret};
    emit draftChanged();
}

void McpServerList::removeHeader(qint32 index)
{
    if (index >= 0 && index < m_headers.size()) {
        m_headers.removeAt(index);
        emit draftChanged();
    }
}

void McpServerList::save()
{
    if (!isSavable()) {
        return;
    }
    m_draft.name = m_draft.name.trimmed();
    m_draft.command = m_draft.command.trimmed();
    m_draft.url = m_draft.url.trimmed();
    m_draft.agents.removeAll(QString{});
    const McpServer before{m_editedRow >= 0 ? m_servers.at(m_editedRow) : McpServer{}};
    m_error = storeSecrets(before.name);
    if (!m_error.isEmpty()) {
        emit draftChanged();
        return;
    }
    m_draft.headers.clear();
    for (const DraftHeader &draft : m_headers) {
        if (draft.header.name.trimmed().isEmpty()) {
            continue;
        }
        McpServer::Header header{draft.header};
        header.name = header.name.trimmed();
        if (header.secret) {
            header.value.clear();
        }
        m_draft.headers.append(header);
    }
    // Secrets of headers taken out, or of a name left behind.
    McpServer gone{before};
    gone.headers.removeIf([this, &before](const McpServer::Header &header) {
        return before.name == m_draft.name && std::ranges::any_of(m_draft.headers, [&header](const auto &kept) {
                   return kept.secret && kept.name == header.name;
               });
    });
    removeSecrets(gone);
    moveSignIn(before);
    if (m_editedRow < 0) {
        beginInsertRows({}, static_cast<int>(m_servers.size()), static_cast<int>(m_servers.size()));
        m_servers.append(m_draft);
        endInsertRows();
    } else {
        m_servers[m_editedRow] = m_draft;
        emit dataChanged(index(m_editedRow), index(m_editedRow));
    }
    store();
    stopEditing();
}

QString McpServerList::storeSecrets(const QString &oldName)
{
    const QString plugin{QString::fromLatin1(kPlugin)};
    for (const DraftHeader &draft : m_headers) {
        if (!draft.header.secret || draft.header.name.trimmed().isEmpty()) {
            continue;
        }
        const QString key{secretKey(m_draft.name, draft.header.name.trimmed())};
        QString value{draft.header.value};
        // Kept as it was: moved over on a rename.
        if (value.isEmpty() && draft.stored) {
            value = secret(secretKey(oldName, draft.header.name.trimmed()));
        }
        if (value.isEmpty()) {
            continue;
        }
        if (const std::expected<void, QString> stored{sdk::Secrets::store(plugin, key, value)}; !stored) {
            return stored.error();
        }
    }
    return {};
}

void McpServerList::removeSecrets(const McpServer &server) const
{
    const QString plugin{QString::fromLatin1(kPlugin)};
    for (const McpServer::Header &header : server.headers) {
        if (header.secret) {
            std::ignore = sdk::Secrets::remove(plugin, secretKey(server.name, header.name));
        }
    }
}

void McpServerList::cancel()
{
    stopEditing();
}

void McpServerList::removeEdited()
{
    if (m_editedRow < 0) {
        stopEditing();
        return;
    }
    removeSecrets(m_servers.at(m_editedRow));
    std::ignore = sdk::Secrets::remove(QString::fromLatin1(kPlugin), oauthKey(m_servers.at(m_editedRow).name));
    beginRemoveRows({}, m_editedRow, m_editedRow);
    m_servers.removeAt(m_editedRow);
    endRemoveRows();
    store();
    stopEditing();
}

void McpServerList::startEditing(qint32 row, McpServer draft)
{
    m_headers.clear();
    for (const McpServer::Header &header : draft.headers) {
        m_headers.append({.header = header, .stored = header.secret});
    }
    m_draft = std::move(draft);
    m_editedRow = row;
    m_editing = true;
    m_error.clear();
    m_signIn.reset();
    m_signInError.clear();
    readSignIn();
    emit editingChanged();
    emit draftChanged();
}

void McpServerList::stopEditing()
{
    if (!m_editing) {
        return;
    }
    m_editing = false;
    m_editedRow = -1;
    m_draft = McpServer{};
    m_headers.clear();
    m_error.clear();
    m_signIn.reset();
    m_signInError.clear();
    m_signedIn = false;
    emit editingChanged();
    emit draftChanged();
    emit signInChanged();
}

QString McpServerList::signInState() const
{
    if (m_editedRow < 0 || m_servers.at(m_editedRow).type == u"stdio"_s) {
        return {};
    }
    if (m_signIn) {
        return u"signingIn"_s;
    }
    return m_signedIn ? u"signedIn"_s : u"signedOut"_s;
}

void McpServerList::readSignIn()
{
    m_signedIn = m_editedRow >= 0 && tokenFromJson(secret(oauthKey(m_servers.at(m_editedRow).name))).has_value();
    emit signInChanged();
}

void McpServerList::signIn()
{
    if (signInState().isEmpty() || m_signIn) {
        return;
    }
    const McpServer &server{m_servers.at(m_editedRow)};
    m_signInError.clear();
    m_signIn = std::make_unique<McpSignIn>(
        QUrl{server.url},
        server.type == u"sse"_s,
        [this, name = server.name](std::expected<McpToken, QString> token) { signInFinished(name, std::move(token)); }
    );
    emit signInChanged();
}

void McpServerList::signInFinished(const QString &server, std::expected<McpToken, QString> token)
{
    // Gone once it has answered: not from its own call.
    m_signIn.release()->deleteLater();
    if (!token) {
        m_signInError = token.error();
    } else if (const std::expected<void, QString> stored{
                   sdk::Secrets::store(QString::fromLatin1(kPlugin), oauthKey(server), tokenToJson(*token))
               };
               !stored) {
        m_signInError = stored.error();
    }
    readSignIn();
}

void McpServerList::signOut()
{
    if (m_editedRow < 0) {
        return;
    }
    m_signIn.reset();
    m_signInError.clear();
    std::ignore = sdk::Secrets::remove(QString::fromLatin1(kPlugin), oauthKey(m_servers.at(m_editedRow).name));
    readSignIn();
}

void McpServerList::moveSignIn(const McpServer &before) const
{
    if (before.name.isEmpty()) {
        return;
    }
    const QString plugin{QString::fromLatin1(kPlugin)};
    const QString token{secret(oauthKey(before.name))};
    const bool sameServer{before.url == m_draft.url && before.type == m_draft.type};
    if (token.isEmpty() || (sameServer && before.name == m_draft.name)) {
        return;
    }
    std::ignore = sdk::Secrets::remove(plugin, oauthKey(before.name));
    if (sameServer) {
        std::ignore = sdk::Secrets::store(plugin, oauthKey(m_draft.name), token);
    }
}

void McpServerList::store() const
{
    QSettings{}.setValue(QString::fromLatin1(mcpServersKey), mcpServersToJson(m_servers));
}

} // namespace kode::plugins::agents
