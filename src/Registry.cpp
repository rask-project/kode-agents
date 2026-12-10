#include "Registry.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <algorithm>

#include <optional>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

// One distribution's package and args as a command: the `program`'s entry
// ("npx" or "uvx") with its package and args.
void applyPackage(const QJsonObject &distribution, const QString &program, Agent &agent)
{
    const QJsonObject entry{distribution.value(program).toObject()};
    const QString package{entry.value(u"package"_s).toString()};
    if (package.isEmpty()) {
        return;
    }
    agent.program = program;
    agent.arguments = {package};
    const QJsonArray args(entry.value(u"args"_s).toArray());
    for (const auto &value : args) {
        const QString argument{value.toString()};
        if (!argument.isEmpty()) {
            agent.arguments.append(argument);
        }
    }
}

QStringList strings(const QJsonValue &value)
{
    QStringList list;
    const QJsonArray array(value.toArray());
    std::ranges::transform(array, std::back_inserter(list), [](const QJsonValue &item) { return item.toString(); });
    return list;
}

QList<Binary> readBinaries(const QJsonObject &binary)
{
    QList<Binary> binaries;
    for (auto entry{binary.begin()}; entry != binary.end(); ++entry) {
        const QJsonObject object{entry.value().toObject()};
        Binary read{
            .platform = entry.key(),
            .archive = object.value(u"archive"_s).toString(),
            .cmd = object.value(u"cmd"_s).toString(),
            .arguments = strings(object.value(u"args"_s)),
            .environment = {},
            .sha256 = object.value(u"sha256"_s).toString(),
        };
        const QJsonObject environment{object.value(u"env"_s).toObject()};
        for (auto variable{environment.begin()}; variable != environment.end(); ++variable) {
            read.environment.append(variable.key() + u'=' + variable.value().toString());
        }
        if (!read.archive.isEmpty() && !read.cmd.isEmpty()) {
            binaries.append(std::move(read));
        }
    }
    return binaries;
}

std::optional<Agent> readAgent(const QJsonObject &object)
{
    Agent agent;
    agent.id = object.value(u"id"_s).toString();
    agent.name = object.value(u"name"_s).toString();
    agent.version = object.value(u"version"_s).toString();
    if (agent.id.isEmpty() || agent.name.isEmpty()) {
        return std::nullopt;
    }
    agent.description = object.value(u"description"_s).toString();
    agent.repository = object.value(u"repository"_s).toString();
    agent.iconUrl = object.value(u"icon"_s).toString();
    const QJsonObject distribution{object.value(u"distribution"_s).toObject()};
    applyPackage(distribution, u"npx"_s, agent);
    if (agent.program.isEmpty()) {
        applyPackage(distribution, u"uvx"_s, agent);
    }
    agent.binaries = readBinaries(distribution.value(u"binary"_s).toObject());
    return agent;
}

} // namespace

bool parseRegistry(QByteArrayView json, QList<Agent> &agents)
{
    const QJsonDocument document{QJsonDocument::fromJson(QByteArray{json})};
    if (!document.isObject() || !document.object().contains(u"agents"_s)) {
        return false;
    }
    agents.clear();
    const QJsonArray list(document.object().value(u"agents"_s).toArray());
    for (const auto &value : list) {
        if (const auto agent = readAgent(value.toObject())) {
            agents.append(*agent);
        }
    }
    return true;
}

QString platformOf(const QString &uname)
{
    const QStringList words{uname.simplified().split(u' ')};
    if (words.size() < 2) {
        return {};
    }
    const QString system{words.first().toLower()};
    const QString machine{words.at(1).toLower()};
    const QString arch{
        machine == u"arm64"_s || machine == u"aarch64"_s  ? u"aarch64"_s
        : machine == u"x86_64"_s || machine == u"amd64"_s ? u"x86_64"_s
                                                          : QString{}
    };
    if (arch.isEmpty() || (system != u"darwin"_s && system != u"linux"_s)) {
        return {};
    }
    return system + u'-' + arch;
}

std::optional<Binary> binaryFor(const Agent &agent, const QString &platform, bool musl)
{
    QStringList wanted{platform};
    if (musl) {
        wanted.prepend(platform + u"-musl"_s);
    }
    for (const QString &name : wanted) {
        if (const auto found{std::ranges::find(agent.binaries, name, &Binary::platform)};
            found != agent.binaries.end()) {
            return *found;
        }
    }
    return std::nullopt;
}

QString registryCacheFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/plugins/agents/registry.json"_s;
}

std::optional<Agent> cachedAgent(const QString &id)
{
    QFile file{registryCacheFile()};
    QList<Agent> agents;
    if (!file.open(QIODevice::ReadOnly) || !parseRegistry(file.readAll(), agents)) {
        return std::nullopt;
    }
    const auto found{std::ranges::find(agents, id, &Agent::id)};
    return found == agents.end() ? std::nullopt : std::optional<Agent>{*found};
}

} // namespace kode::plugins::agents