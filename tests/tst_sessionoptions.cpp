#include "Elicitation.h"
#include "McpAuth.h"
#include "McpServers.h"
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

    void readsForms()
    {
        const QJsonObject schema{
            {"type", "object"},
            {"properties",
             QJsonObject{
                 {"note", QJsonObject{{"type", "string"}, {"description", "Anything"}}},
                 {"site", QJsonObject{{"type", "string"}, {"format", "uri"}}},
                 {"pick",
                  QJsonObject{{"type", "string"}, {"oneOf", QJsonArray{QJsonObject{{"const", "x"}, {"title", "Ex"}}}}}},
                 {"size", QJsonObject{{"type", "number"}, {"minimum", 0.5}, {"maximum", 2}}},
                 {"tags",
                  QJsonObject{
                      {"type", "array"},
                      {"items", QJsonObject{{"anyOf", QJsonArray{QJsonObject{{"const", "a"}, {"title", "A"}}}}}},
                      {"minItems", 1},
                  }},
                 {"when", QJsonObject{{"type", "string"}, {"format", "date-time"}, {"default", "2026-01-01T00:00:00Z"}}
                 },
             }},
            {"required", QJsonArray{"size"}},
        };
        const QVariantList fields(formFields(schema));
        QCOMPARE(fields.size(), 6);
        // The required ones first.
        QCOMPARE(fields.at(0).toMap().value("name").toString(), QString("size"));
        QCOMPARE(fields.at(0).toMap().value("kind").toString(), QString("number"));
        const auto kindOf{[&fields](const QString &name) {
            const auto found{std::ranges::find_if(fields, [&name](const QVariant &field) {
                return field.toMap().value("name").toString() == name;
            })};
            return found->toMap().value("kind").toString();
        }};
        QCOMPARE(kindOf("note"), QString("text"));
        QCOMPARE(kindOf("site"), QString("uri"));
        QCOMPARE(kindOf("pick"), QString("choice"));
        QCOMPARE(kindOf("tags"), QString("multiple"));
        QCOMPARE(kindOf("when"), QString("date-time"));
        QVariantMap values{defaultValues(fields)};
        QCOMPARE(values.value("when").toString(), QString("2026-01-01T00:00:00Z"));

        QCOMPARE(formContent(fields, values).error(), QString("size is required."));
        values.insert("size", "3");
        QCOMPARE(formContent(fields, values).error(), QString("size is 2 at most."));
        values.insert("size", "1.5");
        values.insert("site", "not a link");
        QCOMPARE(formContent(fields, values).error(), QString("site is not a valid uri."));
        values.insert("site", "https://example.com");
        values.insert("pick", "y");
        QCOMPARE(formContent(fields, values).error(), QString("pick has a choice it does not offer."));
        values.insert("pick", "x");
        values.insert("tags", QStringList{"a"});
        const auto content{formContent(fields, values)};
        QVERIFY(content.has_value());
        QCOMPARE(content->value("size").toDouble(), 1.5);
        QCOMPARE(content->value("tags").toArray(), QJsonArray{"a"});
        QVERIFY(!content->contains("note"));
    }

    void givesMcpServers()
    {
        const QList<McpServer> servers{
            McpServer{
                .name = "files",
                .command = "/bin/files",
                .arguments = R"(--root "my dir")",
                .environment = {"TOKEN=1", "junk"},
            },
            McpServer{
                .name = "web",
                .type = "http",
                .url = "https://example.com/mcp",
                .headers = {{.name = "Authorization", .secret = true}, {.name = "X-Plain", .value = "p"}},
            },
            McpServer{.name = "stream", .type = "sse", .url = "https://example.com/sse"},
            McpServer{.name = "theirs", .command = "/bin/theirs", .agents = {"Codex"}},
        };
        QCOMPARE(mcpServersFromJson(mcpServersToJson(servers)), servers);
        const auto secret{[](const QString &key) {
            return key == "mcp/web/Authorization" ? QString("Bearer s") : QString{};
        }};
        const SessionServers claude{sessionServers(servers, "Claude", true, false, secret)};
        QCOMPARE(claude.servers.size(), 2);
        QCOMPARE(claude.leftOut, QStringList{"stream"});
        const QJsonObject files{claude.servers.at(0).toObject()};
        QCOMPARE(files.value("args").toArray(), (QJsonArray{"--root", "my dir"}));
        QCOMPARE(files.value("env").toArray(), (QJsonArray{QJsonObject{{"name", "TOKEN"}, {"value", "1"}}}));
        QVERIFY(!files.contains("type"));
        const QJsonObject web{claude.servers.at(1).toObject()};
        QCOMPARE(web.value("type").toString(), QString("http"));
        QCOMPARE(web.value("headers")[0]["value"].toString(), QString("Bearer s"));
        QCOMPARE(web.value("headers")[1]["value"].toString(), QString("p"));
        // Neither http nor sse; one for another agent.
        const SessionServers codex{sessionServers(servers, "Codex", false, false, secret)};
        QCOMPARE(codex.servers.size(), 2);
        QCOMPARE(codex.leftOut, (QStringList{"web", "stream"}));
        // A secret header kept out of the setting.
        QVERIFY(!mcpServersToJson(servers).contains("Bearer"));
    }

    void givesTheSignInAsAHeader()
    {
        const McpToken token{.accessToken = "abc", .refreshToken = "r", .tokenEndpoint = "https://a/token"};
        const QList<McpServer> servers{
            McpServer{.name = "jira", .type = "http", .url = "https://example.com/mcp"},
            McpServer{
                .name = "own",
                .type = "http",
                .url = "https://example.com/own",
                .headers = {{.name = "authorization", .value = "Bearer mine"}},
            },
        };
        const auto secret{[&token](const QString &key) {
            return key == "mcp/jira/oauth" || key == "mcp/own/oauth" ? tokenToJson(token) : QString{};
        }};
        const SessionServers given{sessionServers(servers, "Qwen Code", true, false, secret)};
        const QJsonArray jira(given.servers.at(0)["headers"].toArray());
        QCOMPARE(jira.size(), 1);
        QCOMPARE(jira[0]["name"].toString(), QString("Authorization"));
        QCOMPARE(jira[0]["value"].toString(), QString("Bearer abc"));
        // The user's own Authorization wins.
        QCOMPARE(given.servers.at(1)["headers"].toArray().size(), 1);
        QCOMPARE(given.servers.at(1)["headers"][0]["value"].toString(), QString("Bearer mine"));
    }

    void readsOAuth()
    {
        QCOMPARE(
            authenticateParameter(
                R"(Bearer resource_metadata="https://h/.well-known/oauth-protected-resource/v2/mcp", scope=read)",
                "resource_metadata"
            ),
            QString("https://h/.well-known/oauth-protected-resource/v2/mcp")
        );
        QCOMPARE(authenticateParameter(R"(Bearer error="x", scope=read)", "scope"), QString("read"));
        QVERIFY(authenticateParameter("Bearer", "scope").isEmpty());
        QCOMPARE(
            protectedResourceUrls(QUrl{"https://mcp.example.com/v2/mcp"}),
            (QList<QUrl>{
                QUrl{"https://mcp.example.com/.well-known/oauth-protected-resource/v2/mcp"},
                QUrl{"https://mcp.example.com/.well-known/oauth-protected-resource"},
            })
        );
        QCOMPARE(
            authorizationServerUrls(QUrl{"https://auth.example.com/tenant"}),
            (QList<QUrl>{
                QUrl{"https://auth.example.com/.well-known/oauth-authorization-server/tenant"},
                QUrl{"https://auth.example.com/.well-known/openid-configuration/tenant"},
                QUrl{"https://auth.example.com/tenant/.well-known/openid-configuration"},
            })
        );
        QCOMPARE(authorizationServerUrls(QUrl{"https://auth.example.com"}).size(), 2);
        // RFC 7636's example.
        QCOMPARE(
            pkceChallenge("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk"),
            QByteArray("E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM")
        );
        QCOMPARE(randomToken().size(), 43);
        QVERIFY(randomToken() != randomToken());
        QCOMPARE(formBody({{"a", "x y"}, {"b", ""}, {"c", "1&2"}}), QByteArray("a=x%20y&c=1%262"));
        QCOMPARE(
            withQuery(QUrl{"https://a/authorize"}, {{"redirect_uri", "http://127.0.0.1:5/callback"}})
                .toString(QUrl::FullyEncoded),
            QString("https://a/authorize?redirect_uri=http%3A%2F%2F127.0.0.1%3A5%2Fcallback")
        );

        const McpToken base{.refreshToken = "old", .tokenEndpoint = "https://a/token", .clientId = "c"};
        const std::optional<McpToken> token{tokenFromAnswer(R"({"access_token":"t","expires_in":3600})", base, 1000)};
        QVERIFY(token.has_value());
        QCOMPARE(token->refreshToken, QString("old"));
        QCOMPARE(token->expiresAt, 1000 + (3600 * 1000));
        QVERIFY(!tokenFromAnswer(R"({"error":"invalid_grant"})", base, 0));
        QCOMPARE(tokenToJson(*tokenFromJson(tokenToJson(*token))), tokenToJson(*token));
        QVERIFY(!needsRefresh(*token, 1000));
        QVERIFY(needsRefresh(*token, 3600 * 1000));
        QVERIFY(!needsRefresh(McpToken{.accessToken = "t", .expiresAt = 1}, 2));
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
            .closeText = "Press Return",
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

    void writesWithoutAskingInYolo()
    {
        const QVariantMap modes{optionFromModes(QJsonDocument::fromJson(R"({"currentModeId": "default",
            "availableModes": [{"id": "default", "name": "Default"}, {"id": "yolo", "name": "YOLO"}]})")
                                                    .object())};
        const QVariantList options{modes};
        QVERIFY(!writesWithoutAsking(options));
        QVERIFY(writesWithoutAsking(withValue(options, modesOption, "yolo")));
        QVERIFY(!writesWithoutAsking({}));
        // Claude Code's mode as a config option of the mode category.
        const QVariantList config(configOptionsFrom(QJsonDocument::fromJson(R"([
            {"id": "mode", "name": "Mode", "type": "select", "category": "mode", "currentValue": "acceptEdits",
             "options": [{"value": "default", "name": "Default"}, {"value": "acceptEdits", "name": "Accept"}]}])")
                                                        .array()));
        QVERIFY(writesWithoutAsking(config));
    }

    void followsTheModeTheAgentChanged()
    {
        // Qwen Code's mode is a config option ("mode"); current_mode_update still names it.
        const QVariantList config(configOptionsFrom(QJsonDocument::fromJson(R"([
            {"id": "model", "name": "Model", "type": "select", "currentValue": "m",
             "options": [{"value": "m", "name": "M"}]},
            {"id": "mode", "name": "Mode", "type": "select", "category": "mode", "currentValue": "auto-edit",
             "options": [{"value": "default", "name": "Default"}, {"value": "auto-edit", "name": "Auto Edit"}]}])")
                                                        .array()));
        const QVariantMap mode{withMode(config, "default").at(1).toMap()};
        QCOMPARE(mode.value("currentValue").toString(), QString("default"));
        QCOMPARE(mode.value("currentName").toString(), QString("Default"));
        QVERIFY(!writesWithoutAsking(withMode(config, "default")));
        // The modes' own option too.
        const QVariantList modes{optionFromModes(QJsonDocument::fromJson(R"({"currentModeId": "yolo",
            "availableModes": [{"id": "default", "name": "Default"}, {"id": "yolo", "name": "YOLO"}]})")
                                                     .object())};
        QCOMPARE(withMode(modes, "default").constFirst().toMap().value("currentValue").toString(), QString("default"));
        QCOMPARE(withMode({}, "default"), QVariantList{});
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
