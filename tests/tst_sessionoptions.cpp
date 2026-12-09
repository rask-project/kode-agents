#include "SessionOptions.h"

#include <QJsonDocument>
#include <QtTest>

using namespace kode::plugins::agents;

class TstSessionOptions : public QObject
{
    Q_OBJECT

private slots:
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
        QCOMPARE(turnStats(12300, 10000, 840, true), QString("12.3 s · ~840 tokens · ~84 tokens/s"));
        QCOMPARE(turnStats(500, 0, 0, false), QString("0.5 s"));
        QCOMPARE(contextUsage(0, 0, 3, "credits"), QString("3.00 credits"));
    }
};

QTEST_MAIN(TstSessionOptions)
#include "tst_sessionoptions.moc"
