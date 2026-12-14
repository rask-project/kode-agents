// A stand-in ACP agent for tst_chat (docs/AGENTS.md, A2–A5): JSON-RPC a line at a
// time on stdio. A prompt "permission" asks for one, "slow" waits for the
// cancel, any other streams a message, a plan and a tool call. With
// --sessions it lists, resumes, deletes, closes and titles sessions and takes
// a system prompt (--no-load: it resumes but does not load); "log" tells what
// it was asked. With --auth it asks to sign in (A6): in a terminal (--login,
// what that runs, signs in) or by itself, its status told, signed out on
// logout — signed in while the file STANDIN_AUTH_FILE names exists. "form"
// and "link" ask the client (A7: elicitation/create), each kind of field;
// "media" tells the images and audio sent with it (A8); "log" also tells
// the MCP servers a session was given (A9).
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

namespace
{

bool g_sessions{false};
bool g_loads{true};
bool g_auth{false};
// The client's elicitation capability, as initialize declared it.
QJsonObject g_elicitation;
// The session the prompt being answered is in.
QString g_session{"s1"};
QString g_cwd;
// --sessions: the sessions it lists, newest first, and what it was asked.
QJsonArray g_listed{
    QJsonObject{{"sessionId", "past-a"}, {"title", "Alpha"}, {"updatedAt", "2026-01-02T10:00:00Z"}},
    QJsonObject{{"sessionId", "past-b"}, {"title", "Beta"}, {"updatedAt", "2026-01-01T10:00:00Z"}},
};
QStringList g_log;

void send(const QJsonObject &message)
{
    QJsonObject framed{message};
    framed.insert("jsonrpc", "2.0");
    std::cout << QJsonDocument{framed}.toJson(QJsonDocument::Compact).toStdString() << '\n' << std::flush;
}

void update(const QJsonObject &content)
{
    send({{"method", "session/update"}, {"params", QJsonObject{{"sessionId", g_session}, {"update", content}}}});
}

void say(const QString &kind, const QString &text)
{
    update({{"sessionUpdate", kind}, {"content", QJsonObject{{"type", "text"}, {"text", text}}}});
}

QJsonArray options(const QString &model)
{
    return QJsonArray{
        QJsonObject{
            {"id", "model"},
            {"name", "Model"},
            {"category", "model"},
            {"type", "select"},
            {"currentValue", model},
            {"options",
             QJsonArray{QJsonObject{
                 {"group", "all"},
                 {"name", "All"},
                 {"options",
                  QJsonArray{
                      QJsonObject{{"value", "fast"}, {"name", "Fast"}},
                      QJsonObject{{"value", "smart"}, {"name", "Smart"}},
                  }}
             }}}
        },
        QJsonObject{{"id", "brave"}, {"name", "Brave"}, {"type", "boolean"}, {"currentValue", true}},
        QJsonObject{
            {"id", "workflow"},
            {"name", "Workflow"},
            {"description", "Prefer workflows"},
            {"type", "select"},
            {"currentValue", "off"},
            {"options",
             QJsonArray{QJsonObject{{"value", "off"}, {"name", "Off"}}, QJsonObject{{"value", "on"}, {"name", "On"}}}}
        },
    };
}

QJsonObject next()
{
    std::string line;
    if (!std::getline(std::cin, line)) {
        std::exit(0);
    }
    return QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();
}

qsizetype listedAt(const QString &id)
{
    for (qsizetype at{0}; at < g_listed.size(); ++at) {
        if (g_listed.at(at)["sessionId"].toString() == id) {
            return at;
        }
    }
    return -1;
}

// session/list two at a time, session/delete, session/close, session/resume, session/set_title
// (kept to 10 characters); false: not one of them.
bool sessions(const QJsonValue &id, const QString &method, const QJsonObject &params)
{
    const QString session{params.value("sessionId").toString()};
    if (method == "session/list") {
        const qsizetype from{params.value("cursor").toString().toLongLong()};
        QJsonObject result{{"sessions", QJsonArray{}}};
        QJsonArray page;
        for (qsizetype at{from}; at < std::min(from + 2, g_listed.size()); ++at) {
            QJsonObject listed{g_listed.at(at).toObject()};
            listed.insert("cwd", params.value("cwd"));
            page.append(listed);
        }
        result.insert("sessions", page);
        if (from + 2 < g_listed.size()) {
            result.insert("nextCursor", QString::number(from + 2));
        }
        send({{"id", id}, {"result", result}});
    } else if (method == "session/delete") {
        g_listed.removeAt(listedAt(session));
        g_log.append("deleted " + session);
        send({{"id", id}, {"result", QJsonObject{}}});
    } else if (method == "session/close") {
        g_log.append("closed " + session);
        send({{"id", id}, {"result", QJsonObject{}}});
    } else if (method == "session/resume") {
        g_log.append("resumed " + session);
        send({{"id", id}, {"result", QJsonObject{}}});
    } else if (method == "session/set_title") {
        const QString title{params.value("title").toString().trimmed().left(10)};
        QJsonObject listed{g_listed.at(listedAt(session)).toObject()};
        listed.insert("title", title);
        g_listed.replace(listedAt(session), listed);
        send({{"id", id}, {"result", QJsonObject{{"title", title}}}});
    } else {
        return false;
    }
    return true;
}

bool signedIn()
{
    return QFile::exists(qEnvironmentVariable("STANDIN_AUTH_FILE"));
}

QJsonObject authStatus()
{
    if (!signedIn()) {
        return {{"state", "unauthenticated"}};
    }
    return {
        {"state", "authenticated"},
        {"accounts",
         QJsonArray{
             QJsonObject{{"label", "Old key"}, {"active", false}},
             QJsonObject{{"label", "Stand-in Pro"}, {"email", "me@example.com"}, {"active", true}},
         }},
    };
}

void setSignedIn(bool in)
{
    QFile file{qEnvironmentVariable("STANDIN_AUTH_FILE")};
    if (in) {
        static_cast<void>(file.open(QIODevice::WriteOnly));
    } else {
        file.remove();
    }
    send({{"method", "auth/status_update"}, {"params", authStatus()}});
}

// --auth: auth/status, authenticate, logout, and session/new refused while signed out; false:
// not one of them.
bool auth(const QJsonValue &id, const QString &method)
{
    if (method == "auth/status") {
        send({{"id", id}, {"result", authStatus()}});
    } else if (method == "authenticate") {
        setSignedIn(true);
        send({{"id", id}, {"result", QJsonObject{}}});
    } else if (method == "logout") {
        setSignedIn(false);
        send({{"id", id}, {"result", QJsonObject{}}});
    } else if (method == "session/new" && !signedIn()) {
        send({{"id", id}, {"error", QJsonObject{{"code", -32000}, {"message", "Sign in first."}}}});
    } else {
        return false;
    }
    return true;
}

// A request to the client, its answer.
QJsonObject ask(qint32 id, const QString &method, const QJsonObject &params)
{
    QJsonObject withSession{params};
    withSession.insert("sessionId", g_session);
    send({{"id", id}, {"method", method}, {"params", withSession}});
    QJsonObject answer{next()};
    while (answer.value("id").toInt() != id || answer.contains("method")) {
        answer = next();
    }
    return answer;
}

QString outcome(const QJsonObject &answer)
{
    return answer.contains("error") ? "error: " + answer.value("error")["message"].toString() : "ok";
}

const QJsonObject kForm{
    {"type", "object"},
    {"title", "Deploy"},
    {"properties",
     QJsonObject{
         {"note", QJsonObject{{"type", "string"}, {"title", "Note"}}},
         {"name", QJsonObject{{"type", "string"}, {"title", "Name"}, {"minLength", 2}}},
         {"email", QJsonObject{{"type", "string"}, {"format", "email"}}},
         {"when", QJsonObject{{"type", "string"}, {"format", "date"}}},
         {"target", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"staging", "production"}}}},
         {"region",
          QJsonObject{
              {"type", "string"},
              {"oneOf",
               QJsonArray{
                   QJsonObject{{"const", "eu"}, {"title", "Europe"}},
                   QJsonObject{{"const", "us"}, {"title", "Americas"}},
               }},
          }},
         {"count", QJsonObject{{"type", "integer"}, {"minimum", 1}, {"maximum", 5}, {"default", 1}}},
         {"ratio", QJsonObject{{"type", "number"}}},
         {"force", QJsonObject{{"type", "boolean"}, {"default", false}}},
         {"tags",
          QJsonObject{
              {"type", "array"},
              {"items", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"a", "b", "c"}}}},
              {"maxItems", 2},
          }},
     }},
    {"required", QJsonArray{"name", "email", "target", "count"}},
};

// "form", "link": the client asked (elicitation/create), what it answered told.
bool elicit(const QString &text)
{
    if (text == "form") {
        if (!g_elicitation.contains("form")) {
            say("agent_message_chunk", "form: not offered");
            return true;
        }
        const QJsonObject answer{
            ask(300, "elicitation/create", {{"mode", "form"}, {"message", "Where to?"}, {"requestedSchema", kForm}})
        };
        const QJsonObject result{answer.value("result").toObject()};
        say("agent_message_chunk",
            "form: " + result.value("action").toString() + " " +
                QString::fromUtf8(QJsonDocument{result.value("content").toObject()}.toJson(QJsonDocument::Compact)));
        return true;
    }
    if (text == "questions") {
        // As Qwen Code asks: a permission with its questions in _meta, the answers beside it.
        const QJsonArray questions{
            QJsonObject{
                {"question", "Which language?"},
                {"header", "Language"},
                {"options", QJsonArray{QJsonObject{{"label", "C++"}}, QJsonObject{{"label", "Rust"}}}},
            },
            QJsonObject{
                {"question", "Which checks?"},
                {"header", "Checks"},
                {"multiSelect", true},
                {"options", QJsonArray{QJsonObject{{"label", "Lint"}}, QJsonObject{{"label", "Tests"}}}},
            },
            QJsonObject{
                {"question", "Anything else?"},
                {"options", QJsonArray{QJsonObject{{"label", "No"}}, QJsonObject{{"label", "Yes"}}}},
            },
        };
        const QJsonObject answer{
            ask(302,
                "session/request_permission",
                {{"toolCall",
                  QJsonObject{
                      {"toolCallId", "q1"},
                      {"title", "AskUserQuestion: Ask user 3 questions"},
                      {"_meta", QJsonObject{{"qwenInteractionKind", "user_question"}, {"qwenQuestions", questions}}},
                  }},
                 {"options",
                  QJsonArray{
                      QJsonObject{{"optionId", "proceed_once"}, {"name", "Allow"}, {"kind", "allow_once"}},
                      QJsonObject{{"optionId", "cancel"}, {"name", "Reject"}, {"kind", "reject_once"}},
                  }}})
        };
        const QJsonObject result{answer.value("result").toObject()};
        say("agent_message_chunk",
            "questions: " + result.value("outcome")["outcome"].toString() + " " +
                result.value("outcome")["optionId"].toString() + " " +
                QString::fromUtf8(QJsonDocument{result.value("answers").toObject()}.toJson(QJsonDocument::Compact)));
        return true;
    }
    if (text == "link") {
        if (!g_elicitation.contains("url")) {
            say("agent_message_chunk", "link: not offered");
            return true;
        }
        const QJsonObject answer{
            ask(301,
                "elicitation/create",
                {{"mode", "url"},
                 {"message", "Sign in to the service"},
                 {"elicitationId", "e1"},
                 {"url", "https://example.com/sign-in"}})
        };
        const QString action{answer.value("result")["action"].toString()};
        if (action == "accept") {
            send({{"method", "elicitation/complete"}, {"params", QJsonObject{{"elicitationId", "e1"}}}});
        }
        say("agent_message_chunk", "link: " + action);
        return true;
    }
    return false;
}

// A10, if the client declared it: "plans" (by id, one in Markdown, one removed), "notice",
// "compact" (a summary in chunks), "subagent" (a child session: its message, its own update,
// its state), "cancelme" (a permission it gives up: $/cancel_request).
bool newerUpdates(const QString &text)
{
    if (text == "plans") {
        const auto plan{[](const QString &id, const QString &content) {
            update(
                {{"sessionUpdate", "plan_update"},
                 {"plan",
                  QJsonObject{
                      {"type", "items"},
                      {"planId", id},
                      {"entries",
                       QJsonArray{QJsonObject{{"content", content}, {"priority", "high"}, {"status", "pending"}}}},
                  }}}
            );
        }};
        plan("p1", "First");
        update(
            {{"sessionUpdate", "plan_update"},
             {"plan", QJsonObject{{"type", "markdown"}, {"planId", "p2"}, {"content", "# Second"}}}}
        );
        plan("p1", "First, again");
        update({{"sessionUpdate", "plan_removed"}, {"planId", "p2"}});
        return true;
    }
    if (text == "follow") {
        const QString folder{g_cwd};
        const auto place{[&folder](const QString &name, qint32 line) {
            QJsonObject location{{"path", folder + '/' + name}};
            if (line > 0) {
                location.insert("line", line);
            }
            return QJsonArray{location};
        }};
        update(
            {{"sessionUpdate", "tool_call"},
             {"toolCallId", "f1"},
             {"title", "Read"},
             {"kind", "read"},
             {"status", "in_progress"},
             {"locations", place("a.txt", 0)}}
        );
        update({{"sessionUpdate", "tool_call_update"}, {"toolCallId", "f1"}, {"locations", place("b.txt", 5)}});
        update({{"sessionUpdate", "tool_call_update"}, {"toolCallId", "f1"}, {"status", "completed"}});
        return true;
    }
    if (text == "notice") {
        update(
            {{"sessionUpdate", "notice"},
             {"severity", "warning"},
             {"title", "Rate limited"},
             {"description", "Retrying in 5 s"}}
        );
        return true;
    }
    if (text == "compact") {
        update({{"sessionUpdate", "compaction_update"}, {"compactionId", "k1"}, {"status", "in_progress"}});
        for (const QString &part : {"Done ", "so far"}) {
            update(
                {{"sessionUpdate", "compaction_summary_chunk"},
                 {"compactionId", "k1"},
                 {"content", QJsonObject{{"type", "text"}, {"text", part}}}}
            );
        }
        update({{"sessionUpdate", "compaction_update"}, {"compactionId", "k1"}, {"status", "completed"}});
        return true;
    }
    if (text == "subagent") {
        update(
            {{"sessionUpdate", "subagent_update"},
             {"sessionId", "c1"},
             {"title", "Explorer"},
             {"description", "Looks around"},
             {"state", QJsonObject{{"state", "running"}}}}
        );
        update(
            {{"sessionUpdate", "session_message"},
             {"messageId", "m1"},
             {"senderSessionId", g_session},
             {"recipientSessionId", "c1"},
             {"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", "Find the tests"}}}}}
        );
        send(
            {{"method", "session/update"},
             {"params",
              QJsonObject{
                  {"sessionId", "c1"},
                  {"update",
                   QJsonObject{
                       {"sessionUpdate", "agent_message_chunk"},
                       {"content", QJsonObject{{"type", "text"}, {"text", "Found them"}}},
                   }},
              }}}
        );
        update({{"sessionUpdate", "subagent_update"}, {"sessionId", "c1"}, {"state", QJsonObject{{"state", "idle"}}}});
        return true;
    }
    if (text == "cancelme") {
        send(
            {{"id", 400},
             {"method", "session/request_permission"},
             {"params",
              QJsonObject{
                  {"sessionId", g_session},
                  {"toolCall", QJsonObject{{"toolCallId", "t9"}, {"title", "Run it"}}},
                  {"options", QJsonArray{QJsonObject{{"optionId", "allow"}, {"name", "Allow"}, {"kind", "allow_once"}}}
                  },
              }}}
        );
        send({{"method", "$/cancel_request"}, {"params", QJsonObject{{"requestId", 400}}}});
        QJsonObject answer{next()};
        while (answer.value("id").toInt() != 400) {
            answer = next();
        }
        say("agent_message_chunk", "cancelled: " + QString::number(answer.value("error")["code"].toInt()));
        return true;
    }
    return false;
}

// "read PATH", "write PATH TEXT", "terminal": the client's files and terminals; "edit PATH OLD NEW":
// the agent's own edit, made on disk, then told as a completed tool call's diff; "rewrite PATH TEXT":
// the whole file written by the agent, its diff without the old text told before it is made.
bool client(const QString &text)
{
    if (newerUpdates(text)) {
        return true;
    }
    if (elicit(text)) {
        return true;
    }
    const QStringList words{text.split(' ')};
    if (words.first() == "read") {
        const QJsonObject answer{ask(200, "fs/read_text_file", {{"path", words.at(1)}, {"line", 2}, {"limit", 1}})};
        say("agent_message_chunk", "read: " + answer.value("result")["content"].toString());
        return true;
    }
    if (words.first() == "write") {
        const QJsonObject answer{
            ask(201, "fs/write_text_file", {{"path", words.at(1)}, {"content", words.mid(2).join(' ') + "\n"}})
        };
        say("agent_message_chunk", "write: " + outcome(answer));
        return true;
    }
    if (words.first() == "edit") {
        QFile file{words.at(1)};
        QString text;
        if (file.open(QIODevice::ReadOnly)) {
            text = QString::fromUtf8(file.readAll());
            file.close();
        }
        text.replace(words.at(2), words.at(3));
        if (file.open(QIODevice::WriteOnly)) {
            file.write(text.toUtf8());
            file.close();
        }
        update(
            {{"sessionUpdate", "tool_call"},
             {"toolCallId", "e1"},
             {"title", "Edit"},
             {"kind", "edit"},
             {"status", "completed"},
             {"content",
              QJsonArray{QJsonObject{
                  {"type", "diff"},
                  {"path", words.at(1)},
                  {"oldText", words.at(2)},
                  {"newText", words.at(3)}
              }}}}
        );
        say("agent_message_chunk", "edited");
        return true;
    }
    if (words.first() == "rewrite") {
        const QJsonArray diff{QJsonObject{
            {"type", "diff"},
            {"path", words.at(1)},
            {"oldText", QJsonValue::Null},
            {"newText", words.mid(2).join(' ') + "\n"}
        }};
        update(
            {{"sessionUpdate", "tool_call"},
             {"toolCallId", "w1"},
             {"title", "Write"},
             {"kind", "edit"},
             {"status", "pending"},
             {"content", diff}}
        );
        // The client reads the file before it changes: a request answered in turn.
        ask(206, "fs/read_text_file", {{"path", words.at(1)}});
        QFile file{words.at(1)};
        if (file.open(QIODevice::WriteOnly)) {
            file.write((words.mid(2).join(' ') + "\n").toUtf8());
        }
        update({{"sessionUpdate", "tool_call_update"}, {"toolCallId", "w1"}, {"status", "completed"}});
        say("agent_message_chunk", "rewritten");
        return true;
    }
    if (words.first() == "terminal") {
        const QString terminal{ask(202, "terminal/create", {{"command", "printf"}, {"args", QJsonArray{"one\\ntwo\\n"}}}
        )
                                   .value("result")["terminalId"]
                                   .toString()};
        update(
            {{"sessionUpdate", "tool_call"},
             {"toolCallId", "t3"},
             {"title", "printf"},
             {"kind", "execute"},
             {"content", QJsonArray{QJsonObject{{"type", "terminal"}, {"terminalId", terminal}}}}}
        );
        const QJsonObject exit{ask(203, "terminal/wait_for_exit", {{"terminalId", terminal}})};
        const QJsonObject output{ask(204, "terminal/output", {{"terminalId", terminal}})};
        ask(205, "terminal/release", {{"terminalId", terminal}});
        say("agent_message_chunk",
            QString{"exit %1: %2"}
                .arg(exit.value("result")["exitCode"].toInt())
                .arg(output.value("result")["output"].toString()));
        return true;
    }
    return false;
}

void prompt(const QJsonValue &id, const QString &text)
{
    if (client(text)) {
    } else if (text == "log") {
        say("agent_message_chunk", g_log.join("; "));
    } else if (text == "permission") {
        send(
            {{"id", 100},
             {"method", "session/request_permission"},
             {"params",
              QJsonObject{
                  {"sessionId", g_session},
                  {"toolCall",
                   QJsonObject{
                       {"toolCallId", "t2"},
                       {"title", "Edit notes.txt"},
                       {"content",
                        QJsonArray{QJsonObject{
                            {"type", "diff"},
                            {"path", "notes.txt"},
                            {"oldText", "two"},
                            {"newText", "2\nzwei"}
                        }}},
                   }},
                  {"options",
                   QJsonArray{
                       QJsonObject{{"optionId", "allow"}, {"name", "Allow"}, {"kind", "allow_once"}},
                       QJsonObject{{"optionId", "reject"}, {"name", "Reject"}, {"kind", "reject_once"}},
                   }},
              }}}
        );
        QJsonObject answer{next()};
        while (answer.value("id").toInt() != 100) {
            answer = next();
        }
        say("agent_message_chunk", "allowed: " + answer.value("result")["outcome"]["optionId"].toString());
    } else if (text == "slow") {
        while (next().value("method").toString() != "session/cancel") {
        }
        send({{"id", id}, {"result", QJsonObject{{"stopReason", "cancelled"}}}});
        return;
    } else {
        say("agent_message_chunk", "Hello ");
        say("agent_message_chunk", "world");
        update(
            {{"sessionUpdate", "plan"},
             {"entries", QJsonArray{QJsonObject{{"content", "Look"}, {"priority", "high"}, {"status", "completed"}}}}}
        );
        update({{"sessionUpdate", "tool_call"}, {"toolCallId", "t1"}, {"title", "Read a.cpp"}, {"kind", "read"}});
        update({{"sessionUpdate", "tool_call_update"}, {"toolCallId", "t1"}, {"status", "completed"}});
        update({{"sessionUpdate", "session_info_update"}, {"title", "Greeting"}});
        update(
            {{"sessionUpdate", "usage_update"},
             {"used", 45200},
             {"size", 200000},
             {"cost", QJsonObject{{"amount", 0.42}, {"currency", "USD"}}}}
        );
    }
    send({{"id", id}, {"result", QJsonObject{{"stopReason", "end_turn"}}}});
}

} // namespace

int main(int argc, char *argv[])
{
    const std::vector<std::string> arguments(argv + 1, argv + argc);
    g_sessions = std::ranges::contains(arguments, "--sessions");
    g_loads = !std::ranges::contains(arguments, "--no-load");
    g_auth = std::ranges::contains(arguments, "--auth");
    if (std::ranges::contains(arguments, "--login")) {
        QFile file{qEnvironmentVariable("STANDIN_AUTH_FILE")};
        std::cout << "signed in with " << qEnvironmentVariable("STANDIN_HOW").toStdString() << '\n';
        return file.open(QIODevice::WriteOnly) ? 0 : 1;
    }
    for (;;) {
        const QJsonObject message{next()};
        const QString method{message.value("method").toString()};
        const QJsonValue id{message.value("id")};
        const QJsonObject params{message.value("params").toObject()};
        if (const QJsonArray servers(params.value("mcpServers").toArray()); !servers.isEmpty()) {
            QStringList given;
            for (const auto &value : servers) {
                const QJsonObject server{value.toObject()};
                given.append(
                    server.value("name").toString() + " " + server.value("type").toString("stdio") + " " +
                    server.value("command").toString() + server.value("url").toString() +
                    (server.contains("headers") ? " " + server.value("headers")[0]["value"].toString() : QString{})
                );
            }
            g_log.append("mcp: " + given.join(", "));
        }
        if (params.contains("systemPrompt")) {
            g_log.append("system: " + params.value("systemPrompt")["content"][0]["text"].toString());
        }
        if ((g_sessions && sessions(id, method, params)) || (g_auth && auth(id, method))) {
            continue;
        }
        if (method == "initialize") {
            g_elicitation = params.value("clientCapabilities")["elicitation"].toObject();
            QJsonObject capabilities{
                {"loadSession", g_loads},
                {"promptCapabilities", QJsonObject{{"image", true}}},
                {"mcpCapabilities", QJsonObject{{"http", true}}}
            };
            if (g_sessions) {
                capabilities.insert(
                    "sessionCapabilities",
                    QJsonObject{
                        {"list", QJsonObject{}},
                        {"delete", QJsonObject{}},
                        {"resume", QJsonObject{}},
                        {"close", QJsonObject{}},
                        {"title", QJsonObject{}},
                        {"systemPrompt", QJsonObject{}},
                    }
                );
            }
            QJsonArray methods;
            if (g_auth) {
                capabilities.insert("auth", QJsonObject{{"status", QJsonObject{}}, {"logout", QJsonObject{}}});
                methods = QJsonArray{
                    QJsonObject{
                        {"id", "login"},
                        {"name", "Log In"},
                        {"type", "terminal"},
                        {"args", QJsonArray{"--login"}},
                        {"env", QJsonObject{{"STANDIN_HOW", "a terminal"}}},
                    },
                    QJsonObject{{"id", "key"}, {"name", "Key"}, {"description", "A key it has"}},
                };
            }
            send(
                {{"id", id},
                 {"result",
                  QJsonObject{
                      {"protocolVersion", params.value("protocolVersion")},
                      {"agentCapabilities", capabilities},
                      {"authMethods", methods},
                  }}}
            );
        } else if (method == "session/new") {
            g_cwd = params.value("cwd").toString();
            if (g_sessions && listedAt("s1") < 0) {
                g_listed.prepend(QJsonObject{{"sessionId", "s1"}, {"updatedAt", "2026-01-03T10:00:00Z"}});
            }
            send(
                {{"id", id},
                 {"result",
                  QJsonObject{
                      {"sessionId", "s1"},
                      {"configOptions", options("fast")},
                      {"modes",
                       QJsonObject{
                           {"currentModeId", "ask"},
                           {"availableModes",
                            QJsonArray{
                                QJsonObject{{"id", "ask"}, {"name", "Ask"}},
                                QJsonObject{{"id", "code"}, {"name", "Code"}},
                                QJsonObject{{"id", "yolo"}, {"name", "YOLO"}}
                            }}
                       }},
                  }}}
            );
            update(
                {{"sessionUpdate", "available_commands_update"},
                 {"availableCommands",
                  QJsonArray{
                      QJsonObject{
                          {"name", "review"},
                          {"description",
                           "Review the changes\nIn detail: every file, every line, a long paragraph that goes on"}
                      },
                      QJsonObject{
                          {"name", "web"},
                          {"description", "Search the web"},
                          {"input", QJsonObject{{"hint", "query"}}}
                      },
                  }}}
            );
        } else if (method == "session/set_config_option") {
            send({{"id", id}, {"result", QJsonObject{{"configOptions", options(params.value("value").toString())}}}});
        } else if (method == "session/set_mode") {
            send({{"id", id}, {"result", QJsonObject{}}});
        } else if (method == "session/load") {
            g_session = params.value("sessionId").toString();
            if (g_sessions) {
                g_log.append("loaded " + g_session);
            }
            say("user_message_chunk", "earlier");
            say("agent_message_chunk", "an answer");
            send({{"id", id}, {"result", QJsonObject{}}});
        } else if (method == "session/prompt") {
            g_session = params.value("sessionId").toString();
            const QJsonArray blocks(params.value("prompt").toArray());
            // "media": the images and audio it was sent (A8), their types and sizes.
            if (blocks.at(0)["text"].toString() == "media") {
                QStringList media;
                for (const auto &value : blocks) {
                    const QJsonObject block{value.toObject()};
                    const QString type{block.value("type").toString()};
                    if (type == "resource_link" && !block.value("mimeType").toString().isEmpty()) {
                        media.append(
                            "link " + block.value("mimeType").toString() + " " + block.value("name").toString()
                        );
                    }
                    if (type == "image" || type == "audio") {
                        media.append(
                            type + " " + block.value("mimeType").toString() + " " +
                            QString::number(
                                QByteArray::fromBase64(block.value("data").toString().toLatin1()).size() > 0
                            )
                        );
                    }
                }
                say("agent_message_chunk", media.join("; "));
                send({{"id", id}, {"result", QJsonObject{{"stopReason", "end_turn"}}}});
                continue;
            }
            prompt(id, blocks.at(0)["text"].toString());
        }
    }
}
