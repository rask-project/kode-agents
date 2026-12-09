#include "SessionList.h"
#include "SessionOptions.h"
#include "SignIn.h"

#include <QJsonDocument>
#include <QtTest>

using namespace kode::plugins::agents;

class TstSessionOptions : public QObject
{
    Q_OBJECT

private slots:
    // docs/AGENTS.md, A5: the plugin's own past sessions and an agent's as one list.
    void mergesPastSessions()
    {
        const QJsonArray sessions(QJsonDocument::fromJson(R"([
            {"sessionId": "a", "cwd": "/p", "title": "Agent's A", "updatedAt": "2026-01-02T10:00:00Z"},
            {"sessionId": "b", "cwd": "/p", "updatedAt": "2026-01-01T10:00:00Z"},
            {"sessionId": "c", "cwd": "/p", "title": "Agent's C", "updatedAt": "2026-01-01T09:00:00Z"},
            {"cwd": "/p"}
        ])")
                                      .array());
        const QVariantList listed(listedSessions(sessions, "Claude", true));
        QCOMPARE(listed.size(), 3);
        QVERIFY(listed.at(0).toMap().value("listed").toBool());
        QVERIFY(listed.at(0).toMap().value("deletable").toBool());
        QVERIFY(!listed.at(1).toMap().contains("title"));

        const QVariantList own{
            QVariantMap{{"id", "own"}, {"agent", "Gemini"}, {"title", "Mine"}, {"updated", "2026-01-03T10:00:00"}},
            // The agent has no title for it: the plugin's.
            QVariantMap{
                {"id", "b"},
                {"agent", "Claude"},
                {"title", "First prompt"},
                {"updated", "2025-12-01T10:00:00"}
            },
            // Named by the user: the user's, and the later time.
            QVariantMap{
                {"id", "c"},
                {"agent", "Claude"},
                {"title", "Named"},
                {"named", true},
                {"updated", "2026-01-04T10:00:00Z"}
            },
        };
        const QVariantList merged(mergedSessions(own, listed));
        QCOMPARE(merged.size(), 4);
        QStringList ids;
        std::ranges::transform(merged, std::back_inserter(ids), [](const QVariant &session) {
            return session.toMap().value("id").toString();
        });
        QCOMPARE(ids, (QStringList{"c", "own", "a", "b"}));
        QCOMPARE(merged.at(0).toMap().value("title").toString(), QString("Named"));
        QVERIFY(merged.at(0).toMap().value("listed").toBool());
        QCOMPARE(merged.at(2).toMap().value("title").toString(), QString("Agent's A"));
        QCOMPARE(merged.at(3).toMap().value("title").toString(), QString("First prompt"));
        QVERIFY(!merged.at(1).toMap().value("listed").toBool());
    }

    // docs/AGENTS.md, A6.
    void readsSignIns()
    {
        const QJsonArray methods(QJsonDocument::fromJson(R"([
            {"id": "claude-ai-login", "name": "Claude", "type": "terminal", "args": ["--cli", "auth", "login"]},
            {"id": "openai", "name": "OpenAI key", "_meta": {"type": "terminal", "args": ["--auth-type=openai"]}},
            {"id": "key", "name": "Key"}
        ])")
                                     .array());
        const QVariantList read(authMethodsFrom(methods));
        QCOMPARE(read.size(), 3);
        QVERIFY(read.at(0).toMap().value("terminal").toBool());
        QCOMPARE(read.at(0).toMap().value("args").toStringList(), (QStringList{"--cli", "auth", "login"}));
        // Qwen Code's older form.
        QVERIFY(read.at(1).toMap().value("terminal").toBool());
        QCOMPARE(read.at(1).toMap().value("args").toStringList(), QStringList{"--auth-type=openai"});
        QVERIFY(!read.at(2).toMap().value("terminal").toBool());

        const AuthStatus status{authStatusFrom(QJsonDocument::fromJson(R"({"state": "authenticated", "accounts": [
            {"label": "API key", "active": false}, {"label": "Claude Pro", "email": "me@example.com", "active": true}
        ]})")
                                                   .object())};
        QCOMPARE(status.state, QString("authenticated"));
        QCOMPARE(status.account, QString("Claude Pro · me@example.com"));
        QCOMPARE(authStatusFrom(QJsonObject{{"state", "_custom"}}).state, QString("unknown"));

        QCOMPARE(shellQuoted("npx"), QString("npx"));
        QCOMPARE(shellQuoted("--auth-type=openai"), QString("--auth-type=openai"));
        QCOMPARE(shellQuoted("it's"), QString(R"('it'\''s')"));
        QCOMPARE(shellQuoted(""), QString("''"));
    }

    void signsInOnAHost()
    {
        const QString script{signInScript(TerminalCommand{
            .folder = "/home/me/project",
            .destination = "me@box",
            .port = "2222",
            .program = "npx",
            .arguments = {"agent", "--login"},
            .environment = {},
            .title = "Sign in",
            .doneText = "Done",
        })};
        const QString expected{R"(ssh -t -o ControlMaster=no -o 'ControlPath=~/.ssh/kode/%C' -p 2222 -- me@box )"
                               R"('cd /home/me/project && exec "$SHELL" -lic '\''npx agent --login'\''')"};
        QVERIFY2(script.contains(expected), qPrintable(script));
    }

    void sendsInstructionsAppended()
    {
        const QJsonObject prompt{systemPrompt("Be brief")};
        QCOMPARE(prompt.value("mode").toString(), QString("append"));
        QCOMPARE(prompt.value("content")[0]["text"].toString(), QString("Be brief"));
    }

    void flattensTheGroups()
    {
        const QVariantList options(configOptionsFrom(QJsonDocument::fromJson(R"([
            {"id": "model", "name": "Model", "type": "select", "currentValue": "b", "options": [
                {"group": "g1", "name": "One", "options": [{"value": "a", "name": "A"}]},
                {"group": "g2", "name": "Two", "options": [{"value": "b", "name": "B"}]}]},
            {"id": "x", "name": "X", "type": "boolean", "currentValue": false}])")
                                                         .array()));
        QCOMPARE(options.size(), 1);
        const QVariantMap model{options.constFirst().toMap()};
        QCOMPARE(model.value("options").toList().size(), 2);
        QCOMPARE(model.value("currentName").toString(), QString("B"));
        QCOMPARE(withValue(options, "model", "a").constFirst().toMap().value("currentName").toString(), QString("A"));
    }

    void completesCommands()
    {
        const QVariantList commands(commandsFrom(QJsonDocument::fromJson(R"([
            {"name": "review"}, {"name": "preview"}, {"name": "web", "input": {"hint": "query"}}])")
                                                     .array()));
        QCOMPARE(commands.at(2).toMap().value("hint").toString(), QString("query"));
        const QVariantList found(commandsMatching(commands, "/rev"));
        QCOMPARE(found.size(), 2);
        QCOMPARE(found.at(0).toMap().value("name").toString(), QString("review"));
        QCOMPARE(commandsMatching(commands, "/").size(), 3);
        QVERIFY(commandsMatching(commands, "/review x").isEmpty());
        QVERIFY(commandsMatching(commands, "review").isEmpty());
    }

    void countsShortly()
    {
        QCOMPARE(shortCount(950), QString("950"));
        QCOMPARE(shortCount(1234), QString("1.2k"));
        QCOMPARE(shortCount(45200), QString("45k"));
        QCOMPARE(shortCount(1200000), QString("1.2M"));
        QCOMPARE(turnStats(12300, 840, true, 84.2), QString("12.3 s · ~840 tokens · ~84 tokens/s"));
        QCOMPARE(turnStats(500, 0, false, 0), QString("0.5 s"));
    }

    void timesOnlyTheBursts()
    {
        WritingMeter meter;
        // A piece every 10 ms (100 a second), a 5 s pause (a tool), then more.
        for (qint64 at{0}; at <= 1000; at += 10) {
            meter.add(at, 4);
        }
        for (qint64 at{6000}; at <= 7000; at += 10) {
            meter.add(at, 4);
        }
        QCOMPARE(meter.characters(), 202 * 4);
        QCOMPARE(qRound(meter.rate()), 100);
        // One piece: nothing timed.
        WritingMeter one;
        one.add(0, 400);
        QCOMPARE(one.rate(), 0.0);
        // Big pieces close together: too little timed to tell.
        WritingMeter chunks;
        chunks.add(0, 2000);
        chunks.add(50, 2000);
        QCOMPARE(chunks.rate(), 0.0);
        QCOMPARE(contextUsage(0, 0, 3, "credits"), QString("3.00 credits"));
    }
};

QTEST_MAIN(TstSessionOptions)
#include "tst_sessionoptions.moc"
