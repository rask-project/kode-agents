#pragma once

#include "Transcript.h"

#include <QElapsedTimer>
#include <QObject>
#include <QUrl>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>

namespace kode::sdk
{
class JsonRpc;
class Process;
} // namespace kode::sdk

namespace kode::plugins::agents
{

// The transcript, as Chat.transcript in QML.
struct TranscriptForeign {
    Q_GADGET
    QML_FOREIGN(kode::plugins::agents::Transcript)
    QML_ANONYMOUS
};

// A folder's conversation with an agent over the ACP (docs/AGENTS.md, stage
// A2): the agent's program started where the folder is (a host's for an
// ssh:// one), JSON-RPC a line at a time on its stdio — initialize, a session
// (new, or a past one loaded), the user's prompts, the agent's updates into
// the transcript, its permission requests answered from the page.
class Chat : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Chats.at(folder) makes them.")
    // stopped, starting, ready, busy (a turn), authenticate (the agent asks to sign in), failed.
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    // The agent running (its name in Settings); empty: none.
    Q_PROPERTY(QString agentName READ agentName NOTIFY stateChanged)
    // The ways the agent offers to sign in: each {id, name, description}.
    Q_PROPERTY(QVariantList authMethods READ authMethods NOTIFY stateChanged)
    Q_PROPERTY(Transcript *transcript READ transcript CONSTANT)
    // The folder's past sessions, newest first: each {id, agent, title, updated}.
    Q_PROPERTY(QVariantList sessions READ sessions NOTIFY sessionsChanged)
    // The session's settings (model, mode, thought level…): each {id, name, description,
    // category, currentValue, currentName, options: [{value, name, description}]}.
    Q_PROPERTY(QVariantList options READ options NOTIFY optionsChanged)
    // The agent's commands, typed as /name: each {name, description, hint}.
    Q_PROPERTY(QVariantList commands READ commands NOTIFY commandsChanged)
    // The context in use and the session's cost ("45k of 200k · $0.42"); empty: not told.
    Q_PROPERTY(QString usage READ usage NOTIFY usageChanged)
    // The agent can load a past session.
    Q_PROPERTY(bool canLoad READ canLoad NOTIFY stateChanged)
public:
    explicit Chat(QUrl folder, QObject *parent = nullptr);
    ~Chat() override;
    Chat(const Chat &) = delete;
    Chat &operator=(const Chat &) = delete;
    Chat(Chat &&) = delete;
    Chat &operator=(Chat &&) = delete;

    [[nodiscard]] QString state() const { return m_state; }
    [[nodiscard]] QString error() const { return m_error; }
    [[nodiscard]] QString agentName() const { return m_agentName; }
    [[nodiscard]] QVariantList authMethods() const { return m_authMethods; }
    [[nodiscard]] Transcript *transcript() { return &m_transcript; }
    [[nodiscard]] QVariantList sessions() const;
    [[nodiscard]] bool canLoad() const noexcept { return m_canLoad; }
    [[nodiscard]] QVariantList options() const { return m_options; }
    [[nodiscard]] QVariantList commands() const { return m_commands; }
    [[nodiscard]] QString usage() const { return m_usage; }

    // A new session with the configured agent of `row` (Settings' order).
    Q_INVOKABLE void start(qint32 row);
    // The past session `id`, with the agent that had it.
    Q_INVOKABLE void load(const QString &id);
    Q_INVOKABLE void send(const QString &text);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void authenticate(const QString &methodId);
    // The permission of the transcript's `row` answered with its option `optionId`.
    Q_INVOKABLE void answerPermission(qint32 row, const QString &optionId, const QString &name);
    // The session's option `id` set to `value`.
    Q_INVOKABLE void setOption(const QString &id, const QString &value);
    // The commands the prompt being typed may complete.
    [[nodiscard]] Q_INVOKABLE QVariantList commandsMatching(const QString &text) const;

signals:
    void stateChanged();
    void sessionsChanged();
    void optionsChanged();
    void commandsChanged();
    void usageChanged();

private:
    // Starts the agent named `name` (or of `row`); then a new session, or `loadId`.
    void launch(qint32 row, const QString &loadId);
    void initialized(const QJsonObject &result);
    void openSession();
    void sessionOpened(const QJsonObject &result);
    // A session/update that is not the conversation's; false: it is.
    bool applySessionUpdate(const QJsonObject &update);
    void countWriting(const QJsonObject &update);
    void turnEnded(const QJsonObject &result);
    void replaceConfigOptions(const QJsonArray &configOptions);
    void setOptions(QVariantList options);
    void requested(const QVariant &id, const QString &method, const QVariant &params);
    void notified(const QString &method, const QVariant &params);
    void processFinished();
    void setState(const QString &state, const QString &error = {});
    void remember(const QString &title);
    [[nodiscard]] QString cwd() const;

    std::unique_ptr<sdk::Process> m_process;
    std::unique_ptr<sdk::JsonRpc> m_rpc;
    Transcript m_transcript;
    QElapsedTimer m_turn;
    QVariantList m_authMethods;
    QVariantList m_options;
    QVariantList m_commands;
    QUrl m_folder;
    QString m_state;
    QString m_error;
    QString m_agentName;
    QString m_sessionId;
    // The session to load once initialized; empty: a new one.
    QString m_loadId;
    QString m_usage;
    // The turn's: the characters the agent wrote, when it first and last wrote (m_turn's ms).
    qint64 m_written{0};
    qint64 m_firstWriting{-1};
    qint64 m_lastWriting{0};
    bool m_canLoad{false};
    bool m_titled{false};
};

} // namespace kode::plugins::agents
