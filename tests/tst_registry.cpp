#include "AgentConfig.h"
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
        "binary": {
          "darwin-aarch64": { "archive": "example.org/bin.tar.gz", "cmd": "./bin-agent", "args": ["acp"],
                              "env": { "BIN_ACP": "1" }, "sha256": "abc" },
          "linux-x86_64": { "archive": "example.org/bin-linux.tar.gz", "cmd": "./bin-agent" },
          "linux-x86_64-musl": { "archive": "example.org/bin-musl.tar.gz", "cmd": "./bin-agent" },
          "windows-x86_64": { "cmd": "bin-agent.exe" }
        }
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

        // A binary distribution (A15): downloaded by Kode, its builds by platform (one without an
        // archive left out).
        QCOMPARE(agents[2].program, QString());
        QVERIFY(downloads(agents[2]));
        QCOMPARE(agents[2].binaries.size(), 3);
        const Binary mac{*binaryFor(agents[2], platformOf("Darwin arm64"), false)};
        QCOMPARE(mac.archive, QString("example.org/bin.tar.gz"));
        QCOMPARE(mac.cmd, QString("./bin-agent"));
        QCOMPARE(mac.arguments, QStringList{"acp"});
        QCOMPARE(mac.environment, QStringList{"BIN_ACP=1"});
        QCOMPARE(mac.sha256, QString("abc"));
        QCOMPARE(
            binaryFor(agents[2], platformOf("Linux x86_64"), false)->archive,
            QString("example.org/bin-linux.tar.gz")
        );
        QCOMPARE(
            binaryFor(agents[2], platformOf("Linux x86_64"), true)->archive,
            QString("example.org/bin-musl.tar.gz")
        );
        QVERIFY(!binaryFor(agents[2], platformOf("Linux aarch64"), false));
        QVERIFY(!downloads(agents[0]));

        const AgentConfig config{fromTemplate(agents[2])};
        QVERIFY(config.download);
        QCOMPARE(config.executable, QString());
        QCOMPARE(config.arguments, QString("acp"));
        QCOMPARE(config.environment, QStringList{"BIN_ACP=1"});
    }

    void namesThePlatform()
    {
        QCOMPARE(platformOf("Darwin arm64"), QString("darwin-aarch64"));
        QCOMPARE(platformOf("Darwin x86_64"), QString("darwin-x86_64"));
        QCOMPARE(platformOf("Linux aarch64\n"), QString("linux-aarch64"));
        QCOMPARE(platformOf("Linux amd64"), QString("linux-x86_64"));
        QCOMPARE(platformOf("FreeBSD amd64"), QString());
        QCOMPARE(platformOf("Linux riscv64"), QString());
        QCOMPARE(platformOf(""), QString());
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