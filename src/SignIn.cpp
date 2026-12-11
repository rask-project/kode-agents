#include "SignIn.h"

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

QString commandLine(const QString &program, const QStringList &arguments, const QVariantMap &environment)
{
    QStringList words;
    if (!environment.isEmpty()) {
        words.append(u"env"_s);
        for (const auto &[name, value] : environment.asKeyValueRange()) {
            words.append(shellQuoted(name + u'=' + value.toString()));
        }
    }
    words.append(shellQuoted(program));
    std::ranges::transform(arguments, std::back_inserter(words), shellQuoted);
    return words.join(u' ');
}

} // namespace

QVariantList authMethodsFrom(const QJsonArray &methods)
{
    QVariantList listed;
    for (const auto &value : methods) {
        const QJsonObject method{value.toObject()};
        const QJsonObject meta{method.value(u"_meta"_s).toObject()};
        const bool terminal{
            method.value(u"type"_s).toString() == u"terminal"_s ||
            (!method.contains(u"type"_s) && meta.value(u"type"_s).toString() == u"terminal"_s)
        };
        const QJsonObject source{method.contains(u"args"_s) || !terminal ? method : meta};
        listed.append(QVariantMap{
            {u"id"_s, method.value(u"id"_s).toString()},
            {u"name"_s, method.value(u"name"_s).toString()},
            {u"description"_s, method.value(u"description"_s).toString()},
            {u"terminal"_s, terminal},
            {u"args"_s, source.value(u"args"_s).toVariant().toStringList()},
            {u"env"_s, source.value(u"env"_s).toObject().toVariantMap()},
        });
    }
    return listed;
}

AuthStatus authStatusFrom(const QJsonObject &status)
{
    static const QStringList known{u"authenticated"_s, u"unauthenticated"_s, u"not_required"_s};
    const QString state{status.value(u"state"_s).toString()};
    QStringList accounts;
    const QJsonArray all(status.value(u"accounts"_s).toArray());
    const bool anyActive{std::ranges::any_of(all, [](const auto &account) {
        return account.toObject().value(u"active"_s).toBool();
    })};
    for (const auto &value : all) {
        const QJsonObject account{value.toObject()};
        if (anyActive && !account.value(u"active"_s).toBool()) {
            continue;
        }
        const QString who{account.value(u"email"_s).toString(account.value(u"name"_s).toString())};
        const QString label{account.value(u"label"_s).toString()};
        accounts.append(who.isEmpty() || who == label ? label : label + u" · "_s + who);
    }
    return AuthStatus{
        .state = known.contains(state) ? state : u"unknown"_s,
        .account = accounts.join(u", "_s),
    };
}

QString shellQuoted(const QString &word)
{
    const bool plain{!word.isEmpty() && std::ranges::all_of(word, [](QChar c) {
        return c.isLetterOrNumber() || QStringView{u"@%+=:,./_-"}.contains(c);
    })};
    if (plain) {
        return word;
    }
    QString quoted{word};
    quoted.replace(u"'"_s, u"'\\''"_s);
    return u"'"_s + quoted + u"'"_s;
}

QString signInScript(const TerminalCommand &command)
{
    QStringList lines{
        u"#!/bin/sh"_s,
        u"rm -f \"$0\""_s,
        u"clear"_s,
        u"printf '%s\\n\\n' "_s + shellQuoted(command.title),
    };
    const QString run{commandLine(command.program, command.arguments, command.environment)};
    if (command.destination.isEmpty()) {
        lines.append(u"cd "_s + shellQuoted(command.folder) + u" || exit 1"_s);
        lines.append(run);
    } else {
        // The host's login shell, as Kode's agent finds programs there.
        const QString remote{
            u"cd "_s + shellQuoted(command.folder) + u" && exec \"$SHELL\" -lic "_s + shellQuoted(run)
        };
        QStringList ssh{
            u"ssh"_s,
            u"-t"_s,
            u"-o"_s,
            u"ControlMaster=no"_s,
            u"-o"_s,
            shellQuoted(u"ControlPath=~/.ssh/kode/%C"_s),
        };
        if (!command.port.isEmpty()) {
            ssh.append({u"-p"_s, shellQuoted(command.port)});
        }
        ssh.append({u"--"_s, shellQuoted(command.destination), shellQuoted(remote)});
        lines.append(ssh.join(u' '));
    }
    lines.append({
        u"status=$?"_s,
        u"echo"_s,
        u"if [ \"$status\" -eq 0 ]; then printf '%s\\n' "_s + shellQuoted(command.doneText) + u"; fi"_s,
        // A failure stays on screen: a terminal's tab closes with its script.
        u"if [ \"$status\" -ne 0 ]; then printf '%s' "_s + shellQuoted(command.closeText) + u"; read -r _; fi"_s,
        u"exit \"$status\""_s,
    });
    return lines.join(u'\n') + u'\n';
}

} // namespace kode::plugins::agents
