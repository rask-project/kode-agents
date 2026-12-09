#include "AgentConfig.h"

#include <QtTest>

using namespace kode::plugins::agents;

class TstAgentConfig : public QObject
{
    Q_OBJECT

private slots:
    void fillsFromTheTemplate()
    {
        const AgentConfig config{fromTemplate(Agent{
            .id = "claude-code-acp",
            .name = "Claude Agent",
            .iconUrl = "cdn.example.org/claude.svg",
            .program = "npx",
            .arguments = {"@zed-industries/claude-code-acp@0.12.0", "--acp"},
        })};
        QCOMPARE(config.name, QString("Claude Agent"));
        QCOMPARE(config.templateId, QString("claude-code-acp"));
        QCOMPARE(config.executable, QString("npx"));
        QCOMPARE(config.arguments, QString("@zed-industries/claude-code-acp@0.12.0 --acp"));
    }

    void keepsArgumentsThroughJoinAndSplit()
    {
        const QStringList arguments{"plain", "with space", "a\"quote", "back\\slash"};
        QCOMPARE(splitArguments(joinArguments(arguments)), arguments);
    }

    void roundTripsThroughJson()
    {
        const AgentConfig config{
            .name = "Mine",
            .templateId = "",
            .iconUrl = "",
            .executable = "/usr/local/bin/agent",
            .arguments = "--acp",
            .environment = {"KEY=value"},
        };
        const QList<AgentConfig> list{agentsFromJson(agentsToJson({config, config}))};
        QCOMPARE(list.size(), 2);
        const AgentConfig &back{list.at(1)};
        QCOMPARE(back.name, config.name);
        QCOMPARE(back.executable, config.executable);
        QCOMPARE(back.arguments, config.arguments);
        QCOMPARE(back.environment, config.environment);
        QVERIFY(agentsFromJson("").isEmpty());
        QVERIFY(agentsFromJson("not json").isEmpty());
    }

    void readsEnvironmentChanges()
    {
        const QVariantMap changes{environmentChanges({"A=1", "B=x=y", "=nameless", "C"})};
        QCOMPARE(changes.size(), 3);
        QCOMPARE(changes.value("A").toString(), QString("1"));
        QCOMPARE(changes.value("B").toString(), QString("x=y"));
        QCOMPARE(changes.value("C").toString(), QString());
    }
};

QTEST_MAIN(TstAgentConfig)
#include "tst_agentconfig.moc"
