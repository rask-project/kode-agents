#include "ClientFiles.h"
#include "PromptContext.h"

#include <QJsonArray>
#include <QJsonObject>

#include <QtTest>

using namespace kode::plugins::agents;

namespace
{

QString applied(QString text, const QList<TextEdit> &edits)
{
    // Back to front: each edit's position stays right.
    for (auto edit{edits.crbegin()}; edit != edits.crend(); ++edit) {
        text.replace(edit->position, edit->count, edit->text);
    }
    return text;
}

} // namespace

class TstClientFiles : public QObject
{
    Q_OBJECT

private slots:
    void summarizesAnAgentsChange()
    {
        QCOMPARE(quickSummary("a\nb\nc", "a\nB\nB2\nc"), QString("+2 \u22121"));
        QCOMPARE(quickSummary("", "x\ny"), QString("+2 \u22120"));
        QCOMPARE(applied("one two one", "one", "1"), std::optional<QString>("1 two one"));
        QCOMPARE(applied("made", "absent", "x"), std::nullopt);
        QCOMPARE(applied("", "", "new"), std::optional<QString>("new"));
    }

    void runsOnAHostThroughEnv()
    {
        QCOMPARE(withEnvironment("npx", {"a"}, {}).program, QString("npx"));
        const HostCommand command{withEnvironment("npx", {"a"}, {{"KEY", "v"}, {"GONE", ""}})};
        QCOMPARE(command.program, QString("env"));
        QCOMPARE(command.arguments, QStringList({"-u", "GONE", "KEY=v", "npx", "a"}));
    }

    void sendsContextAlong()
    {
        const QUrl here{QUrl::fromLocalFile("/p/Main.qml")};
        const QUrl host{"ssh://me@box/home/me/main.cpp"};
        QCOMPARE(agentUri(host), QString("file:///home/me/main.cpp"));
        const QList<Attachment> attached{
            {.url = here, .name = "Main.qml"},
            {.url = here,
             .name = "Main.qml",
             .text = "Item {}",
             .firstLine = 3,
             .lastLine = 4,
             .kind = Attachment::Kind::Selection},
            {.url = host, .name = "main.cpp", .text = "1:1 error: x", .kind = Attachment::Kind::Problems},
        };
        QCOMPARE(attachmentLabel(attached.at(1)), QString("Main.qml:3\u20134"));
        const auto text{[](const QUrl &) { return QString("whole"); }};

        const QJsonArray embedded(promptBlocks("fix", attached, true, text));
        QCOMPARE(embedded.size(), 4);
        QCOMPARE(embedded.at(0)["text"].toString(), QString("fix"));
        QCOMPARE(embedded.at(1)["resource"]["text"].toString(), QString("whole"));
        QCOMPARE(embedded.at(2)["resource"]["uri"].toString(), QString("file:///p/Main.qml#L3-L4"));
        QCOMPARE(embedded.at(3)["text"].toString(), QString("Problems in /home/me/main.cpp:\n1:1 error: x"));

        // The document in view: a link even where context is embedded.
        const QJsonArray view(
            promptBlocks("x", {{.url = here, .name = "Main.qml", .kind = Attachment::Kind::InView}}, true, text)
        );
        QCOMPARE(view.at(1)["type"].toString(), QString("resource_link"));

        // Without embedded context: a link, and the selection as text.
        const QJsonArray plain(promptBlocks("fix", attached, false, text));
        QCOMPARE(plain.at(1)["type"].toString(), QString("resource_link"));
        QVERIFY(plain.at(2)["text"].toString().startsWith("/p/Main.qml, lines 3\u20134:\n```\nItem {}"));
    }

    void readsLines()
    {
        const QString text{"a\nb\nc\nd"};
        QCOMPARE(linesOf(text, 0, 0), text);
        QCOMPARE(linesOf(text, 2, 2), QString("b\nc\n"));
        QCOMPARE(linesOf(text, 4, 0), QString("d"));
        QCOMPARE(linesOf(text, 9, 1), QString());
    }

    void makesTheEditsOfTheRuns()
    {
        const QString before{"one\ntwo\nthree\nfour\n"};
        const QString after{"one\n2\nthree\nfour\nfive\n"};
        const QList<LineRun> runs{
            {.before = 1, .beforeCount = 1, .after = 1, .afterCount = 1},
            {.before = 4, .beforeCount = 0, .after = 4, .afterCount = 1}
        };
        const QList<TextEdit> edits{editsFor(before, after, runs)};
        QCOMPARE(edits.size(), 2);
        QCOMPARE(edits.at(0).position, 4);
        QCOMPARE(applied(before, edits), after);
        QCOMPARE(changeSummary(runs), QString("+2 −1"));
        // What a review left out, by the lines of what the agent wrote.
        QCOMPARE(
            rejectedLines({{.before = 0, .beforeCount = 1, .after = 2, .afterCount = 1}}),
            QString("line 3 of your content")
        );
        QCOMPARE(
            rejectedLines(
                {{.before = 0, .beforeCount = 0, .after = 2, .afterCount = 2},
                 {.before = 5, .beforeCount = 1, .after = 8, .afterCount = 1},
                 {.before = 9, .beforeCount = 2, .after = 12, .afterCount = 0}}
            ),
            QString("lines 3–4 and 9 of your content and the removal after line 12")
        );
        // A last line without its newline.
        QCOMPARE(
            applied("a\nb", editsFor("a\nb", "a\nc", {{.before = 1, .beforeCount = 1, .after = 1, .afterCount = 1}})),
            QString("a\nc")
        );
    }

    void namesFilesWhereTheFolderIs()
    {
        QCOMPARE(fileUrl(QUrl::fromLocalFile("/p"), "/p/a.cpp"), QUrl::fromLocalFile("/p/a.cpp"));
        QCOMPARE(fileUrl(QUrl{"ssh://host/home/me/p"}, "/home/me/p/a.cpp"), QUrl{"ssh://host/home/me/p/a.cpp"});
    }

    void keepsTheOutputsEnd()
    {
        QByteArray output{"abc\xc3\xa9xyz"};
        QVERIFY(!keepWithin(output, 0));
        QVERIFY(keepWithin(output, 4));
        // Not in the middle of é.
        QCOMPARE(output, QByteArray("xyz"));
        QByteArray small{"ok"};
        QVERIFY(!keepWithin(small, 10));
    }
};

QTEST_MAIN(TstClientFiles)
#include "tst_clientfiles.moc"
