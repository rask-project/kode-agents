#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace kode::plugins::agents
{

// Signing in to an agent (docs/AGENTS.md, stage A6), pure: what the tests reach.

// initialize's authMethods: each {id, name, description, terminal, args, env} — a terminal
// one run by the client (its type, or the older `_meta.type`), the others the agent's
// (`authenticate`).
[[nodiscard]] QVariantList authMethodsFrom(const QJsonArray &methods);

// auth/status or auth/status_update: `state` authenticated, unauthenticated, not_required or
// unknown (a value not known); `account` the accounts in use, as shown ("Claude Pro").
struct AuthStatus {
    QString state;
    QString account;

    bool operator==(const AuthStatus &) const = default;
};
[[nodiscard]] AuthStatus authStatusFrom(const QJsonObject &status);

// A word as sh reads it back: in single quotes unless plain.
[[nodiscard]] QString shellQuoted(const QString &word);

// A terminal sign-in: the agent's program with the method's arguments and environment, run in
// `folder` — here, or on `destination` (ssh's user@host, `port` when not 22) through Kode's
// master connection where it is open.
struct TerminalCommand {
    QString folder;
    QString destination;
    QString port;
    QString program;
    QStringList arguments;
    QVariantMap environment;
    // Shown first, and when it ends well.
    QString title;
    QString doneText;
    // Shown after a failure, waiting for Return.
    QString closeText;
};
// The .command script a terminal runs (Konsoll's in Kode, else Terminal): it removes itself, then
// runs the command.
[[nodiscard]] QString signInScript(const TerminalCommand &command);

} // namespace kode::plugins::agents
