#pragma once

#include <QByteArrayView>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace kode::plugins::agents
{

// A binary distribution for one platform ("darwin-aarch64", "linux-x86_64-musl"…):
// its archive (or the program itself), the program in it (`cmd`, relative), its
// arguments and environment (NAME=value), its checksum when the registry gives one.
struct Binary {
    QString platform;
    QString archive;
    QString cmd;
    QStringList arguments;
    QStringList environment;
    QString sha256;
};

// One agent of the ACP's registry (registry.json,
// https://cdn.agentclientprotocol.com): what it is and how to start it.
// The npx and uvx distributions start as commands (`program`); a binary
// one (docs/AGENTS.md, A15) is downloaded by Kode where the agent runs
// (`binaries`, by platform).
struct Agent {
    QString id;
    QString name;
    QString version;
    QString description;
    QString repository;
    QString iconUrl;
    // "npx" or "uvx" with its package and args; empty: not startable here.
    QString program;
    QStringList arguments;
    QList<Binary> binaries;
};

// Downloaded by Kode: no command, a binary distribution.
[[nodiscard]] inline bool downloads(const Agent &agent)
{
    return agent.program.isEmpty() && !agent.binaries.isEmpty();
}

// The registry's platform for `uname -sm`'s output ("Darwin arm64", "Linux x86_64"); empty: none.
[[nodiscard]] QString platformOf(const QString &uname);
// The agent's binary for `platform`; on musl (`musl`) its musl build first.
[[nodiscard]] std::optional<Binary> binaryFor(const Agent &agent, const QString &platform, bool musl);
// The registry as AgentRegistry keeps it, and an agent of it.
[[nodiscard]] QString registryCacheFile();
[[nodiscard]] std::optional<Agent> cachedAgent(const QString &id);

// The registry's agents, in its order; false when the bytes are not a
// registry. An agent without an id or a name is left out.
[[nodiscard]] bool parseRegistry(QByteArrayView json, QList<Agent> &agents);

} // namespace kode::plugins::agents