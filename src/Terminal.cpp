#include "Terminal.h"

#include "ClientFiles.h"

#include <Kode/Sdk/Process.h>

#include <QJsonArray>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{

Terminal::Terminal(QString id, const QJsonObject &params, const QUrl &folder, QObject *parent)
    : QObject{parent}
    , m_process{std::make_unique<sdk::Process>()}
    , m_id{std::move(id)}
    , m_limit{params.value(u"outputByteLimit"_s).toInteger()}
{
    const QString command{params.value(u"command"_s).toString()};
    QStringList arguments;
    for (const auto &value : params.value(u"args"_s).toArray()) {
        arguments.append(value.toString());
    }
    m_commandLine = (QStringList{command} + arguments).join(u' ');
    QVariantMap environment;
    for (const auto &value : params.value(u"env"_s).toArray()) {
        const QJsonObject variable{value.toObject()};
        environment.insert(variable.value(u"name"_s).toString(), variable.value(u"value"_s).toString());
    }
    const QString cwd{params.value(u"cwd"_s).toString()};
    // stderr with stdout, as a terminal shows them: through sh, here or on a host.
    const QStringList shell{QStringList{u"-c"_s, u"exec \"$0\" \"$@\" 2>&1"_s, command} + arguments};
    if (folder.scheme() == u"ssh"_s) {
        const HostCommand onHost{withEnvironment(u"/bin/sh"_s, shell, environment)};
        m_process->setProgram(onHost.program);
        m_process->setArguments(onHost.arguments);
    } else {
        m_process->setProgram(u"/bin/sh"_s);
        m_process->setArguments(shell);
        m_process->setEnvironment(environment);
    }
    m_process->setFolder(cwd.isEmpty() ? folder : fileUrl(folder, cwd));
    connect(m_process.get(), &sdk::Process::readyRead, this, [this]() {
        m_output += m_process->readAll();
        m_truncated = keepWithin(m_output, m_limit) || m_truncated;
        emit outputChanged();
    });
    connect(m_process.get(), &sdk::Process::finished, this, &Terminal::finished);
    m_process->start();
}

Terminal::~Terminal() = default;

QJsonObject Terminal::outputAnswer() const
{
    QJsonObject answer{{u"output"_s, output()}, {u"truncated"_s, m_truncated}};
    if (const std::optional<QJsonObject> status{exitStatus()}; status.has_value()) {
        answer.insert(u"exitStatus"_s, *status);
    }
    return answer;
}

std::optional<QJsonObject> Terminal::exitStatus() const
{
    if (!m_exited) {
        return std::nullopt;
    }
    return QJsonObject{{u"exitCode"_s, m_exitCode}, {u"signal"_s, QJsonValue::Null}};
}

void Terminal::whenExited(std::function<void(const QJsonObject &)> done)
{
    if (const std::optional<QJsonObject> status{exitStatus()}; status.has_value()) {
        done(*status);
        return;
    }
    m_waiting.append(std::move(done));
}

void Terminal::kill()
{
    m_process->terminate();
}

void Terminal::finished()
{
    m_output += m_process->readAll();
    m_truncated = keepWithin(m_output, m_limit) || m_truncated;
    m_exitCode = m_process->exitCode();
    m_error = m_process->error();
    if (!m_error.isEmpty()) {
        m_output += (m_output.isEmpty() ? QByteArray{} : "\n"_ba) + m_error.toUtf8();
    }
    m_exited = true;
    emit outputChanged();
    emit exited();
    const QJsonObject status{exitStatus().value_or(QJsonObject{})};
    for (const auto &done : std::exchange(m_waiting, {})) {
        done(status);
    }
}

} // namespace kode::plugins::agents
