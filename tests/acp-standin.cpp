// A stand-in ACP agent for tst_chat (docs/AGENTS.md, A5): JSON-RPC a line at a
// time on stdio. A prompt "permission" asks for one, "slow" waits for the
// cancel, any other streams a message, a plan and a tool call.
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <iostream>
#include <string>

namespace
{

void send(const QJsonObject &message)
{
    QJsonObject framed{message};
    framed.insert("jsonrpc", "2.0");
    std::cout << QJsonDocument{framed}.toJson(QJsonDocument::Compact).toStdString() << '\n' << std::flush;
}

void update(const QJsonObject &content)
{
    send({{"method", "session/update"}, {"params", QJsonObject{{"sessionId", "s1"}, {"update", content}}}});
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

// A request to the client, its answer.
QJsonObject ask(qint32 id, const QString &method, const QJsonObject &params)
{
    QJsonObject withSession{params};
    withSession.insert("sessionId", "s1");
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

// "read PATH", "write PATH TEXT", "terminal": the client's files and terminals.
bool client(const QString &text)
{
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
    } else if (text == "permission") {
        send(
            {{"id", 100},
             {"method", "session/request_permission"},
             {"params",
              QJsonObject{
                  {"sessionId", "s1"},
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

int main()
{
    for (;;) {
        const QJsonObject message{next()};
        const QString method{message.value("method").toString()};
        const QJsonValue id{message.value("id")};
        const QJsonObject params{message.value("params").toObject()};
        if (method == "initialize") {
            send(
                {{"id", id},
                 {"result",
                  QJsonObject{
                      {"protocolVersion", params.value("protocolVersion")},
                      {"agentCapabilities", QJsonObject{{"loadSession", true}}},
                      {"authMethods", QJsonArray{}},
                  }}}
            );
        } else if (method == "session/new") {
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
                                QJsonObject{{"id", "code"}, {"name", "Code"}}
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
            say("user_message_chunk", "earlier");
            say("agent_message_chunk", "an answer");
            send({{"id", id}, {"result", QJsonObject{}}});
        } else if (method == "session/prompt") {
            prompt(id, params.value("prompt").toArray().at(0)["text"].toString());
        }
    }
}
