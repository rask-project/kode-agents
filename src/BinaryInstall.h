#pragma once

#include "Registry.h"

#include <QObject>
#include <QUrl>

#include <expected>
#include <functional>
#include <memory>

namespace kode::sdk
{
class Process;
} // namespace kode::sdk

namespace kode::plugins::agents
{

// A binary distribution made ready where an agent runs (docs/AGENTS.md,
// A15), as Qt Creator's dlwrapper: this Mac's build, or the folder's host's
// (`uname -sm`, musl's build first on musl), downloaded (curl, else wget),
// checked against the registry's checksum when it gives one and extracted
// into a cache folder by agent and version — this Mac's cache, a host's
// ~/.cache/kode/agents —, the agent's other versions removed; once there it
// is not downloaded again. One shell script, run here or there by Process.
class BinaryInstall : public QObject
{
    Q_OBJECT
public:
    // The program's path where it runs with its build's arguments and environment (NAME=value).
    struct Installed {
        QString program;
        QStringList arguments;
        QStringList environment;
    };
    // What was installed, or why it is not there.
    using Done = std::function<void(std::expected<Installed, QString>)>;

    BinaryInstall(Agent agent, const QUrl &folder, Done done, QObject *parent = nullptr);
    ~BinaryInstall() override;
    BinaryInstall(const BinaryInstall &) = delete;
    BinaryInstall &operator=(const BinaryInstall &) = delete;
    BinaryInstall(BinaryInstall &&) = delete;
    BinaryInstall &operator=(BinaryInstall &&) = delete;

    // The script: sh -c script kode-install <cache> <id> <version> <archive> <sha256> <cmd>.
    [[nodiscard]] static QString script();

private:
    void probed();
    void install(const QString &platform, bool musl);
    void installed();
    void finish(std::expected<Installed, QString> result);
    [[nodiscard]] QString failure() const;

    Agent m_agent;
    Binary m_binary;
    QUrl m_folder;
    Done m_done;
    std::unique_ptr<sdk::Process> m_process;
};

} // namespace kode::plugins::agents
