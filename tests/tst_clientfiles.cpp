#include "ClientFiles.h"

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
