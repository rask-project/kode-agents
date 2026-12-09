#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QUrl>
#include <QVariant>

#include <functional>
#include <memory>
#include <optional>

namespace kode::sdk
{
class Process;
} // namespace kode::sdk

namespace kode::plugins::agents
{

// A command an agent runs (terminal/create, docs/AGENTS.md stage A3): its
// program where the folder is (a host's for an ssh:// one), stdout and stderr
// together, kept within the agent's byte limit, its exit status; killed and
// released when the agent says.
class Terminal : public QObject
{
    Q_OBJECT
public:
    // terminal/create's params; `folder`: where an empty cwd runs.
    Terminal(QString id, const QJsonObject &params, const QUrl &folder, QObject *parent = nullptr);
    ~Terminal() override;
    Terminal(const Terminal &) = delete;
    Terminal &operator=(const Terminal &) = delete;
    Terminal(Terminal &&) = delete;
    Terminal &operator=(Terminal &&) = delete;

    [[nodiscard]] QString id() const { return m_id; }
    // The command as typed, for the page.
    [[nodiscard]] QString commandLine() const { return m_commandLine; }
    [[nodiscard]] QString output() const { return QString::fromUtf8(m_output); }
    // terminal/output's answer.
    [[nodiscard]] QJsonObject outputAnswer() const;
    // terminal/wait_for_exit's answer; none while it runs.
    [[nodiscard]] std::optional<QJsonObject> exitStatus() const;
    // `done` once it has exited (at once if it has).
    void whenExited(std::function<void(const QJsonObject &)> done);
    void kill();

signals:
    void outputChanged();
    void exited();

private:
    void finished();

    std::unique_ptr<sdk::Process> m_process;
    QList<std::function<void(const QJsonObject &)>> m_waiting;
    QByteArray m_output;
    QString m_id;
    QString m_commandLine;
    QString m_error;
    qint64 m_limit{0};
    qint32 m_exitCode{0};
    bool m_truncated{false};
    bool m_exited{false};
};

} // namespace kode::plugins::agents
