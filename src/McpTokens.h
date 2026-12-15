#pragma once

#include "McpServers.h"

#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>

#include <functional>

namespace kode::plugins::agents
{

// The servers' sign-ins renewed before a session gets them (docs/AGENTS.md, A9): those near
// their end, one renewal per server however many sessions wait for it.
class McpTokens : public QObject
{
    Q_OBJECT
public:
    // `done` with the servers whose sign-in could not be renewed (sign in again in Settings);
    // at once when none needs it; never once `context` is gone.
    static void
    refresh(const QList<McpServer> &servers, QObject *context, std::function<void(const QStringList &failed)> done);

private:
    struct Waiting {
        QPointer<QObject> context;
        std::function<void(const QStringList &)> done;
        QSet<QString> servers;
        QStringList failed;
    };

    static McpTokens &instance();
    void start(const QString &server);
    void finish(const QString &server, bool renewed);

    QList<Waiting> m_waiting;
    QSet<QString> m_running;
};

} // namespace kode::plugins::agents
