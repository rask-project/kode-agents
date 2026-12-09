#include "Registry.h"

#include <QtTest>

using namespace kode::plugins::agents;

namespace
{

// A registry of the shape the ACP's carries (docs/AGENTS.md, section 2):
// an npx agent, a uvx one, a binary-only one and one without an id. The
// URLs carry no scheme: moc's lexer ends a raw string at a "//".
constexpr auto registry = R"({
  "version": "1.0.0",
  "agents": [
    {
      "id": "claude-code-acp",
      "name": "Claude Agent",
      "version": "0.12.0",
      "description": "Claude Code as an ACP agent",
      "repository": "github.com/zed-industries/claude-code-acp",
      "icon": "cdn.example.org/claude.svg",
      "distribution": {
        "npx": { "package": "@zed-industries/claude-code-acp@0.12.0", "args": ["--acp"] }
      }
    },
    {
      "id": "py-agent",
      "name": "Py Agent",
      "version": "1.0.0",
      "distribution": { "uvx": { "package": "py-agent" } }
    },
    {
      "id": "bin-agent",
      "name": "Bin Agent",
      "version": "2.0.0",
      "distribution": {
        "binary": { "darwin-aarch64": { "archive": "example.org/bin.tar.gz", "cmd": "bin-agent" } }
      }
    },
    { "name": "No Id" }
  ]
})";

} // namespace

class TstRegistry : public QObject
{
    Q_OBJECT

private slots:
    void readsTheAgents()
    {
        QList<Agent> agents;
        QVERIFY(parseRegistry(registry, agents));
        QCOMPARE(agents.size(), 3);

        QCOMPARE(agents[0].id, QString("claude-code-acp"));
        QCOMPARE(agents[0].name, QString("Claude Agent"));
        QCOMPARE(agents[0].version, QString("0.12.0"));
        QCOMPARE(agents[0].description, QString("Claude Code as an ACP agent"));
        QCOMPARE(agents[0].repository, QString("github.com/zed-industries/claude-code-acp"));
        QCOMPARE(agents[0].iconUrl, QString("cdn.example.org/claude.svg"));
        QCOMPARE(agents[0].program, QString("npx"));
        QCOMPARE(agents[0].arguments, (QStringList{"@zed-industries/claude-code-acp@0.12.0", "--acp"}));

        QCOMPARE(agents[1].program, QString("uvx"));
        QCOMPARE(agents[1].arguments, (QStringList{"py-agent"}));

        // A binary's archive is not downloaded (A0): listed, not startable.
        QCOMPARE(agents[2].program, QString());
        QCOMPARE(agents[2].arguments, QStringList());
    }

    void refusesWhatIsNotARegistry()
    {
        QList<Agent> agents;
        QVERIFY(!parseRegistry("", agents));
        QVERIFY(!parseRegistry("[]", agents));
        QVERIFY(!parseRegistry("{\"version\": \"1.0.0\"}", agents));
    }
};

QTEST_MAIN(TstRegistry)
#include "tst_registry.moc"