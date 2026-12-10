#include "Transcript.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QtTest>

using namespace kode::plugins::agents;

namespace
{

QJsonObject update(const char *json)
{
    return QJsonDocument::fromJson(json).object();
}

QString textAt(const Transcript &transcript, qint32 row)
{
    return transcript.data(transcript.index(row), Transcript::TextRole).toString();
}

} // namespace

class TstTranscript : public QObject
{
    Q_OBJECT

private slots:
    void reviewsAToolsChange()
    {
        Transcript transcript;
        const QJsonArray diff{QJsonObject{{"type", "diff"}, {"path", "/p/a.txt"}, {"oldText", "x"}, {"newText", "y\nz"}}
        };
        transcript.apply({{"sessionUpdate", "tool_call"}, {"toolCallId", "t1"}, {"title", "Edit"}, {"content", diff}});
        QCOMPARE(transcript.items().at(0).detail, QString("/p/a.txt  +2 \u22121"));
        QVERIFY(transcript.data(transcript.index(0), Transcript::ReviewableRole).toBool());
        // Its permission takes the tool call's change.
        transcript.addPermission(1, {{"toolCallId", "t1"}, {"title", "Edit"}}, {});
        QCOMPARE(transcript.changeAt(1)->after, QString("y\nz"));
        QCOMPARE(transcript.items().at(1).detail, QString("+2 \u22121"));
        QVERIFY(!transcript.changeAt(5));
    }

    void joinsTheChunksOfAMessage()
    {
        Transcript transcript;
        transcript.addUser("Hi");
        transcript.apply(
            update(R"({"sessionUpdate": "agent_message_chunk", "content": {"type": "text", "text": "Hel"}})")
        );
        transcript.apply(update(R"({"sessionUpdate": "agent_message_chunk", "content": {"type": "text", "text": "lo"}})"
        ));
        transcript.apply(update(R"({"sessionUpdate": "agent_thought_chunk", "content": {"type": "text", "text": "hm"}})"
        ));
        transcript.apply(
            update(R"({"sessionUpdate": "agent_message_chunk", "content": {"type": "text", "text": "More"}})")
        );
        QCOMPARE(transcript.rowCount({}), 4);
        QCOMPARE(textAt(transcript, 1), QString("Hello"));
        QCOMPARE(transcript.items().at(2).kind, QString("thought"));
        QCOMPARE(textAt(transcript, 3), QString("More"));
        // Another message id: another message.
        transcript.apply(update(R"({"sessionUpdate": "agent_message_chunk", "messageId": "b",
            "content": {"type": "text", "text": "New"}})"));
        QCOMPARE(transcript.rowCount({}), 5);
    }

    void followsAToolCall()
    {
        Transcript transcript;
        transcript.apply(update(R"({"sessionUpdate": "tool_call", "toolCallId": "t1", "title": "Read a.cpp",
            "kind": "read", "status": "pending", "locations": [{"path": "/p/a.cpp", "line": 3}]})"));
        transcript.apply(update(R"({"sessionUpdate": "tool_call_update", "toolCallId": "t1", "status": "completed",
            "content": [{"type": "content", "content": {"type": "text", "text": "12 lines"}}]})"));
        QCOMPARE(transcript.rowCount({}), 1);
        const Transcript::Item &tool{transcript.items().constFirst()};
        QCOMPARE(tool.title, QString("Read a.cpp"));
        QCOMPARE(tool.toolKind, QString("read"));
        QCOMPARE(tool.status, QString("completed"));
        QCOMPARE(tool.detail, QString("12 lines"));
        // An update of a call never announced is left out.
        transcript.apply(update(R"({"sessionUpdate": "tool_call_update", "toolCallId": "t9", "status": "failed"})"));
        QCOMPARE(transcript.rowCount({}), 1);
    }

    void replacesTheTurnsPlan()
    {
        Transcript transcript;
        transcript.addUser("Do it");
        transcript.apply(update(R"({"sessionUpdate": "plan", "entries": [
            {"content": "One", "priority": "high", "status": "pending"}]})"));
        transcript.apply(update(R"({"sessionUpdate": "agent_message_chunk", "content": {"type": "text", "text": "x"}})")
        );
        transcript.apply(update(R"({"sessionUpdate": "plan", "entries": [
            {"content": "One", "priority": "high", "status": "completed"},
            {"content": "Two", "priority": "low", "status": "pending"}]})"));
        QCOMPARE(transcript.rowCount({}), 3);
        QCOMPARE(transcript.items().at(1).entries.size(), 2);
        // The next turn's plan is its own.
        transcript.addUser("Again");
        transcript.apply(update(R"({"sessionUpdate": "plan", "entries": []})"));
        QCOMPARE(transcript.rowCount({}), 5);
    }

    void asksAndCancelsPermissions()
    {
        Transcript transcript;
        transcript.apply(update(R"({"sessionUpdate": "tool_call", "toolCallId": "t1", "title": "Run make",
            "kind": "execute", "status": "pending"})"));
        const QJsonArray options{QJsonDocument::fromJson(R"([{"optionId": "a", "name": "Allow", "kind": "allow_once"},
            {"optionId": "r", "name": "Reject", "kind": "reject_once"}])")
                                     .array()};
        transcript.addPermission(7, update(R"({"toolCallId": "t1", "title": "Run make"})"), options);
        transcript.addPermission(8, update(R"({"toolCallId": "t1", "title": "Run make"})"), options);
        QCOMPARE(transcript.answerPermission(1, "Allow"), QVariant{7});
        QCOMPARE(transcript.answerPermission(1, "Allow"), QVariant{});
        QCOMPARE(transcript.cancelTurn().permissions, QVariantList{8});
        QCOMPARE(transcript.items().at(0).status, QString("cancelled"));
        QCOMPARE(transcript.items().at(1).status, QString("answered"));
    }

    void takesTheTitle()
    {
        Transcript transcript;
        transcript.apply(update(R"({"sessionUpdate": "session_info_update", "title": "Refactor"})"));
        QCOMPARE(transcript.title(), QString("Refactor"));
    }

    // A14's ⌘F: the rows holding the text, the last one shown, followed as items come.
    void findsInTheConversation()
    {
        Transcript transcript;
        transcript.addUser("Make it faster");
        transcript.apply(update(
            R"({"sessionUpdate": "agent_message_chunk", "content": {"type": "text", "text": "The loop is slow"}})"
        ));
        transcript.addNotice("Stopped.");
        transcript.find("SLOW", false, false);
        QCOMPARE(transcript.found(), QList<qint32>({1}));
        QCOMPARE(transcript.foundRow(), 1);
        transcript.addUser("Why slow?");
        QCOMPARE(transcript.found(), QList<qint32>({1, 3}));
        QCOMPARE(transcript.foundRow(), 1);
        transcript.findNext();
        QCOMPARE(transcript.foundRow(), 3);
        transcript.findNext();
        QCOMPARE(transcript.foundRow(), 1);
        transcript.findPrevious();
        QCOMPARE(transcript.foundRow(), 3);

        transcript.find("SLOW", true, false);
        QVERIFY(transcript.found().isEmpty());
        QCOMPARE(transcript.foundRow(), -1);
        transcript.find("fast|stop", false, true);
        QCOMPARE(transcript.found(), QList<qint32>({0, 2}));
        QCOMPARE(transcript.foundRow(), 2);
        transcript.find("(", false, true);
        QVERIFY(!transcript.findError().isEmpty());
        QVERIFY(transcript.found().isEmpty());
        transcript.find("", false, false);
        QVERIFY(transcript.findError().isEmpty());
        QVERIFY(transcript.found().isEmpty());
    }

    // A14's export.
    void writesMarkdown()
    {
        Transcript transcript;
        transcript.apply(update(R"({"sessionUpdate": "session_info_update", "title": "Speed"})"));
        transcript.addUser("Make it faster");
        transcript.apply(
            update(R"({"sessionUpdate": "agent_thought_chunk", "content": {"type": "text", "text": "Look first"}})")
        );
        transcript.apply(
            update(R"({"sessionUpdate": "agent_message_chunk", "content": {"type": "text", "text": "Reading it."}})")
        );
        transcript.apply(
            update(R"({"sessionUpdate": "tool_call", "toolCallId": "t1", "title": "Run ls", "kind": "execute",)"
                   R"( "content": [{"type": "content", "content": {"type": "text", "text": "a ```b```"}}]})")
        );
        transcript.apply(update(
            R"({"sessionUpdate": "plan", "entries": [{"content": "Look", "priority": "high", "status": "completed"},)"
            R"( {"content": "Fix", "priority": "high", "status": "pending"}]})"
        ));
        transcript.addNotice("Stopped.");
        const QString markdown{transcript.markdown("Claude")};
        QVERIFY2(
            markdown.startsWith("# Speed\n\n## You\n\nMake it faster\n\n> Look first\n\n## Claude\n\nReading it."),
            qPrintable(markdown)
        );
        QVERIFY2(markdown.contains("- **Run ls**\n\n````\na ```b```\n````"), qPrintable(markdown));
        QVERIFY2(markdown.contains("**Plan**\n- [x] Look\n- [ ] Fix"), qPrintable(markdown));
        QVERIFY(markdown.endsWith("*Stopped.*\n"));
    }
};

QTEST_MAIN(TstTranscript)
#include "tst_transcript.moc"
