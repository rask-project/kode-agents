#include "AgentConfig.h"
#include "Chat.h"
#include "ChatTabs.h"
#include "Chats.h"
#include "McpServers.h"
#include "Registry.h"
#include "SessionOptions.h"
#include "SignIn.h"

#include <Kode/Sdk/Host.h>
#include <Kode/Sdk/Process.h>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

using namespace kode::plugins::agents;
using namespace kode::sdk;

namespace
{

// A program run here, as Kode runs a plugin's.
class LocalRun : public ProcessRun
{
public:
    explicit LocalRun(Process &process)
    {
        QObject::connect(&m_process, &QProcess::started, &process, [&process]() { process.runStarted(); });
        QObject::connect(&m_process, &QProcess::readyReadStandardOutput, &process, [this, &process]() {
            process.runOutput(m_process.readAllStandardOutput());
        });
        QObject::connect(&m_process, &QProcess::readyReadStandardError, &process, [this, &process]() {
            process.runErrors(m_process.readAllStandardError());
        });
        QObject::connect(&m_process, &QProcess::finished, &process, [&process](int code) {
            process.runFinished(code, {});
        });
        QObject::connect(&m_process, &QProcess::errorOccurred, &process, [this, &process](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) {
                process.runFinished(-1, m_process.errorString());
            }
        });
        QProcessEnvironment environment{QProcessEnvironment::systemEnvironment()};
        for (const auto &[name, value] : process.environment().asKeyValueRange()) {
            environment.insert(name, value.toString());
        }
        m_process.setProcessEnvironment(environment);
        m_process.start(process.program(), process.arguments());
    }
    ~LocalRun() override
    {
        m_process.disconnect();
        m_process.kill();
        m_process.waitForFinished(1000);
    }
    LocalRun(const LocalRun &) = delete;
    LocalRun &operator=(const LocalRun &) = delete;
    LocalRun(LocalRun &&) = delete;
    LocalRun &operator=(LocalRun &&) = delete;

    void write(QByteArrayView bytes) override { m_process.write(bytes.toByteArray()); }
    void closeWrite() override { m_process.closeWriteChannel(); }
    void terminate() override { m_process.terminate(); }

private:
    QProcess m_process;
};

// A Host running programs here and nothing else, for the plugin's own tests (no Kode).
class FakeHost : public Host
{
public:
    [[nodiscard]] std::unique_ptr<ProcessRun> startProcess(Process &process) override
    {
        return std::make_unique<LocalRun>(process);
    }

    void readFile(const QUrl &file, const QObject *, BytesRead done) override
    {
        QFile reader{file.toLocalFile()};
        if (!reader.open(QIODevice::ReadOnly)) {
            done(std::unexpected{QString{"not readable"}});
            return;
        }
        done(reader.readAll());
    }
    void writeFile(const QUrl &file, const QByteArray &bytes, const QObject *, Written done) override
    {
        QFile writer{file.toLocalFile()};
        if (!writer.open(QIODevice::WriteOnly)) {
            done(std::unexpected{QString{"not writable"}});
            return;
        }
        writer.write(bytes);
        done({});
    }
    void stat(const QUrl &, const QObject *, Stated done) override { done(std::unexpected{QString{}}); }
    void list(const QUrl &, const QObject *, Listed done) override { done(std::unexpected{QString{}}); }
    void trash(const QUrl &, const QObject *, Written done) override { done(std::unexpected{QString{}}); }
    void
    diffLines(const QString &before, const QString &after, const QObject *, std::function<void(QList<LineChange>)> done)
        override
    {
        // All of it, as one run.
        done({LineChange{.before = 0, .beforeCount = before.count('\n'), .after = 0, .afterCount = after.count('\n')}});
    }
    void setBuildFolder(const QUrl &, const QUrl &) override {}
    [[nodiscard]] QUrl buildFolder(const QUrl &) const override { return {}; }
    [[nodiscard]] QUrl activeFolder() const override { return {}; }
    [[nodiscard]] QVariant setting(const QString &, const QString &) const override { return {}; }
    void setSetting(const QString &, const QString &, const QVariant &) override {}
    [[nodiscard]] QList<quint64> documents() const override { return {}; }
    [[nodiscard]] quint64 activeDocument() const override { return 0; }
    [[nodiscard]] ViewRef *activeView() const override { return nullptr; }
    [[nodiscard]] DocumentState documentState(quint64) const override { return {}; }
    [[nodiscard]] qint64 length(quint64) const override { return 0; }
    [[nodiscard]] qint64 lineCount(quint64) const override { return 0; }
    [[nodiscard]] QString text(quint64, qint64, qint64) const override { return {}; }
    [[nodiscard]] QString line(quint64, qint64) const override { return {}; }
    [[nodiscard]] qint64 lineAt(quint64, qint64) const override { return 0; }
    [[nodiscard]] qint64 lineStart(quint64, qint64) const override { return 0; }
    bool applyEdits(quint64, const QList<Edit> &) override { return false; }
    bool save(quint64) override { return false; }
    void setMarks(quint64, const QList<LineMark> &, QObject *) override {}
    void setLabels(quint64, const QList<LineLabel> &, const QList<LabelRun> &, qint64, QObject *) override {}
    void setBands(quint64, const QList<LineBand> &) override {}
    void setActions(quint64, const QList<LineAction> &) override {}
    [[nodiscard]] bool labelColumn(quint64) const override { return false; }
    void setLabelColumn(quint64, bool) override {}
    void open(const QUrl &, qint32, qint32) override {}
    // Konsoll's konsoll.run, as Kode runs it where that plugin is installed.
    bool runCommand(const QString &command, const QUrl &target) override
    {
        ran = command;
        ranOn = target;
        return command == "konsoll.run";
    }
    QString ran;
    QUrl ranOn;
    void findFiles(
        const QUrl &folder,
        const QString &query,
        qint32,
        const QObject *,
        const std::function<void(QList<QUrl>)> &done
    ) override
    {
        done({QUrl::fromLocalFile(folder.toLocalFile() + "/src/" + query + ".cpp")});
    }
    void preview(const QUrl &file, qint32 line) override
    {
        previews.append(file.fileName() + ':' + QString::number(line));
    }
    QStringList previews;
    void compare(const QUrl &, const QString &, const QString &, const QStringList &) override {}
    void openText(const QUrl &, const QString &, const QString &) override {}
    void merge(const QUrl &, const QString &) override {}
    void openFolder(const QUrl &, bool) override {}
    void closeFolder(const QUrl &) override {}
    void followMove(const QUrl &, const QUrl &) override {}
    void watch(const QUrl &) override {}
    void unwatch(const QUrl &) override {}
    void decorateFiles(const QUrl &, const QList<FileDecoration> &) override {}
    void setProblems(const QString &, const QUrl &, const QList<Problem> &) override {}
    void clearProblems(const QString &) override {}
    [[nodiscard]] PluginInfo pluginFor(const QUrl &) const override { return {}; }
    [[nodiscard]] QObject *service(const QString &) const override { return nullptr; }
    void setBadge(const QString &, const QUrl &, const QString &) override {}
    void setContext(const QString &, const QString &) override {}
    void notify(const QString &title, const QString &body, const QString &tag) override
    {
        notified.append({title, body, tag});
    }
    QList<QStringList> notified;
    void showPage(const QString &) override {}
    void registerCommand(Command &) override {}
};

qsizetype rowOf(const Transcript &transcript, const QString &kind)
{
    const auto &items{transcript.items()};
    for (qsizetype row{items.size() - 1}; row >= 0; --row) {
        if (items.at(row).kind == kind) {
            return row;
        }
    }
    return -1;
}

} // namespace

class TstChat : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settings.path());
        const QList<AgentConfig> agents{
            AgentConfig{
                .name = "Stand-in",
                .templateId = {},
                .iconUrl = {},
                .executable = STANDIN,
                .arguments = {},
                .environment = {},
                .instructions = {}
            },
            AgentConfig{
                .name = "Missing",
                .templateId = {},
                .iconUrl = {},
                .executable = "/no/such/agent",
                .arguments = {},
                .environment = {},
                .instructions = {}
            },
            AgentConfig{
                .name = "Lister",
                .templateId = {},
                .iconUrl = {},
                .executable = STANDIN,
                .arguments = "--sessions",
                .environment = {},
                .instructions = "Be brief"
            },
            AgentConfig{
                .name = "Resumer",
                .templateId = {},
                .iconUrl = {},
                .executable = STANDIN,
                .arguments = "--sessions --no-load",
                .environment = {},
                .instructions = {}
            },
            AgentConfig{
                .name = "Guarded",
                .templateId = {},
                .iconUrl = {},
                .executable = STANDIN,
                .arguments = "--auth",
                .environment = {"STANDIN_AUTH_FILE=" + authFile()},
                .instructions = {}
            },
            AgentConfig{
                .name = "Downloaded",
                .templateId = "standin-binary",
                .iconUrl = {},
                .executable = {},
                .arguments = {},
                .environment = {},
                .instructions = {},
                .download = true
            },
            AgentConfig{
                .name = "No npx",
                .templateId = "standin-binary",
                .iconUrl = {},
                .executable = "/no/such/folder/npx",
                .arguments = "some-package --acp",
                .environment = {},
                .instructions = {}
            },
        };
        QSettings{}.setValue(agentsKey, agentsToJson(agents));
        QStandardPaths::setTestModeEnabled(true);
    }

    void talksWithAnAgent()
    {
        ChatTabs tabs{QUrl::fromLocalFile(m_folder.path())};
        tabs.open(0);
        QCOMPARE(tabs.current(), 0);
        Chat &chat{*tabs.currentChat()};
        QCOMPARE(chat.state(), QString("starting"));
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(chat.agentName(), QString("Stand-in"));
        // The modes as an option (the agent has no mode among its options); the boolean one left out.
        QCOMPARE(chat.options().size(), 3);
        QCOMPARE(chat.options().at(0).toMap().value("id").toString(), QString(modesOption));
        QCOMPARE(chat.options().at(1).toMap().value("currentName").toString(), QString("Fast"));
        chat.setOption("model", "smart");
        QTRY_COMPARE(chat.options().at(1).toMap().value("currentName").toString(), QString("Smart"));
        QCOMPARE(chat.options().size(), 3);
        chat.setOption(modesOption, "code");
        QTRY_COMPARE(chat.options().at(0).toMap().value("currentName").toString(), QString("Code"));
        QTRY_COMPARE(chat.commands().size(), 2);
        QCOMPARE(chat.commandsMatching("/we").size(), 1);

        chat.send("hi");
        QCOMPARE(chat.state(), QString("busy"));
        QTRY_COMPARE(chat.state(), QString("ready"));
        const Transcript &transcript{*chat.transcript()};
        QCOMPARE(transcript.items().at(0).kind, QString("user"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "agent")).text, QString("Hello world"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "plan")).entries.size(), 1);
        QCOMPARE(transcript.items().at(rowOf(transcript, "tool")).status, QString("completed"));
        QVERIFY(transcript.items().at(rowOf(transcript, "stats")).text.contains("~3 tokens"));
        QCOMPARE(chat.usage(), QString("45k of 200k · $0.42"));
        // Remembered for the folder, titled by the agent.
        QCOMPARE(tabs.sessions().size(), 1);
        QCOMPARE(tabs.sessions().constFirst().toMap().value("title").toString(), QString("Greeting"));
        QCOMPARE(chat.title(), QString("Greeting"));

        chat.send("permission");
        QTRY_VERIFY(rowOf(transcript, "permission") >= 0);
        const auto permission{static_cast<qint32>(rowOf(transcript, "permission"))};
        QCOMPARE(transcript.items().at(permission).entries.size(), 2);
        chat.answerPermission(permission, "allow", "Allow");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "agent")).text, QString("allowed: allow"));

        chat.send("slow");
        chat.cancel();
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(transcript.items().at(transcript.items().size() - 2).text, QString("Stopped."));
        QCOMPARE(transcript.items().constLast().kind, QString("stats"));

        tabs.close(0);
        QCOMPARE(tabs.current(), -1);
        QCOMPARE(tabs.rowCount({}), 0);
    }

    void answersElicitations()
    {
        ChatTabs tabs{QUrl::fromLocalFile(m_folder.path())};
        tabs.open(0);
        Chat &chat{*tabs.currentChat()};
        QTRY_COMPARE(chat.state(), QString("ready"));
        const Transcript &transcript{*chat.transcript()};

        chat.send("form");
        QTRY_VERIFY(rowOf(transcript, "elicitation") >= 0);
        const auto form{static_cast<qint32>(rowOf(transcript, "elicitation"))};
        const Transcript::Item &asked{transcript.items().at(form)};
        QCOMPARE(asked.title, QString("Deploy"));
        QCOMPARE(asked.text, QString("Where to?"));
        QCOMPARE(asked.entries.size(), 10);
        // Checked against the schema; what is wrong told on the card.
        // The required ones first; the integer's default given.
        QCOMPARE(asked.entries.at(0).toMap().value("name").toString(), QString("count"));
        QCOMPARE(asked.values.value("count").toInt(), 1);
        chat.acceptElicitation(form);
        QCOMPARE(transcript.items().at(form).error, QString("email is required."));
        chat.setElicitationValue(form, "name", "Ann");
        chat.setElicitationValue(form, "email", "ann");
        chat.acceptElicitation(form);
        QCOMPARE(transcript.items().at(form).error, QString("email is not a valid email."));
        chat.setElicitationValue(form, "email", "ann@example.com");
        chat.setElicitationValue(form, "target", "production");
        chat.setElicitationValue(form, "region", "eu");
        chat.setElicitationValue(form, "count", "3");
        chat.setElicitationValue(form, "force", true);
        chat.setElicitationValue(form, "tags", QStringList{"a", "c"});
        chat.acceptElicitation(form);
        QCOMPARE(transcript.items().at(form).status, QString("accepted"));
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(
            transcript.items().at(rowOf(transcript, "agent")).text,
            QString("form: accept "
                    "{\"count\":3,\"email\":\"ann@example.com\",\"force\":true,\"name\":\"Ann\",\"region\":\"eu\","
                    "\"tags\":[\"a\",\"c\"],\"target\":\"production\"}")
        );

        chat.send("form");
        QTRY_COMPARE(transcript.items().at(rowOf(transcript, "elicitation")).status, QString("pending"));
        chat.declineElicitation(static_cast<qint32>(rowOf(transcript, "elicitation")));
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "agent")).text, QString("form: decline {}"));

        // Stop answers it as cancelled.
        chat.send("form");
        QTRY_COMPARE(transcript.items().at(rowOf(transcript, "elicitation")).status, QString("pending"));
        chat.cancel();
        QCOMPARE(transcript.items().at(rowOf(transcript, "elicitation")).status, QString("cancelled"));
        QTRY_COMPARE(transcript.items().at(rowOf(transcript, "agent")).text, QString("form: cancel {}"));
        QTRY_COMPARE(chat.state(), QString("ready"));

        // Qwen Code's questions, asked as a permission.
        const qsizetype before{rowOf(transcript, "elicitation")};
        chat.send("questions");
        QTRY_VERIFY(rowOf(transcript, "elicitation") > before);
        const auto questions{static_cast<qint32>(rowOf(transcript, "elicitation"))};
        QCOMPARE(transcript.items().at(questions).entries.size(), 6);
        chat.setElicitationValue(questions, "0", "Rust");
        chat.setElicitationValue(questions, "1", QStringList{"Lint", "Tests"});
        chat.setElicitationValue(questions, "2.other", "Keep it short");
        chat.acceptElicitation(questions);
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(
            transcript.items().at(rowOf(transcript, "agent")).text,
            QString("questions: selected proceed_once {\"0\":\"Rust\",\"1\":\"Lint, Tests\",\"2\":\"Keep it short\"}")
        );
        QVERIFY(rowOf(transcript, "permission") < 0);

        chat.send("link");
        QTRY_VERIFY(transcript.items().at(rowOf(transcript, "elicitation")).detail == "https://example.com/sign-in");
        const auto link{static_cast<qint32>(rowOf(transcript, "elicitation"))};
        QCOMPARE(chat.openElicitation(link), QString("https://example.com/sign-in"));
        QCOMPARE(transcript.items().at(link).status, QString("opened"));
        QTRY_COMPARE(transcript.items().at(link).status, QString("completed"));
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "agent")).text, QString("link: accept"));
        tabs.close(0);
    }

    void sendsImages()
    {
        ChatTabs tabs{QUrl::fromLocalFile(m_folder.path())};
        tabs.open(0);
        Chat &chat{*tabs.currentChat()};
        QTRY_COMPARE(chat.state(), QString("ready"));
        QVERIFY(chat.takesImages());
        QVERIFY(!chat.takesAudio());

        QImage small{40, 20, QImage::Format_RGB32};
        small.fill(Qt::red);
        const QString smallPath{m_folder.filePath("small.png")};
        QVERIFY(small.save(smallPath));
        // Larger than an agent takes: scaled down.
        QImage large{3200, 1600, QImage::Format_RGB32};
        large.fill(Qt::blue);
        const QString largePath{m_folder.filePath("large.jpg")};
        QVERIFY(large.save(largePath));
        QFile audio{m_folder.filePath("voice.wav")};
        QVERIFY(audio.open(QIODevice::WriteOnly));
        audio.write("RIFF");
        audio.close();

        chat.attachFiles({QUrl::fromLocalFile(smallPath), QUrl::fromLocalFile(largePath)});
        QCOMPARE(chat.preparing(), 2);
        QTRY_COMPARE(chat.preparing(), 0);
        QCOMPARE(chat.attachmentIcons().count("photo"), 2);
        // Each image its own stack, of one.
        const QVariantList stacks = chat.attachmentStacks();
        QCOMPARE(std::ranges::count_if(stacks, [](const QVariant &stack) { return stack.toMap()["count"] == 1; }), 2);
        chat.attachFiles({QUrl::fromLocalFile(audio.fileName())});
        QTRY_COMPARE(chat.attachmentError(), QString("The agent does not take audio."));

        chat.send("media");
        QTRY_COMPARE(chat.state(), QString("ready"));
        const Transcript &transcript{*chat.transcript()};
        // The small one as it is; the large one re-encoded.
        QCOMPARE(
            transcript.items().at(rowOf(transcript, "agent")).text,
            QString("image image/png 1; image image/png 1")
        );
        QCOMPARE(transcript.items().at(rowOf(transcript, "user")).entries.size(), 2);
        QCOMPARE(chat.attachmentIcons().count("photo"), 0);
        tabs.close(0);
    }

    void sendsAVideosFrames()
    {
        ChatTabs tabs{QUrl::fromLocalFile(m_folder.path())};
        tabs.open(0);
        Chat &chat{*tabs.currentChat()};
        QTRY_COMPARE(chat.state(), QString("ready"));

        // 12 seconds: a frame each 2, with the file one chip; its stack shows 5 of them.
        const QUrl clip{QUrl::fromLocalFile(CLIP)};
        chat.attachFiles({clip});
        QTRY_COMPARE(chat.preparing(), 0);
        QCOMPARE(chat.attachments(), QStringList{"clip.mov, 6 frames"});
        const QVariantMap stack{chat.attachmentStacks().constFirst().toMap()};
        QCOMPARE(stack["count"].toInt(), 6);
        QCOMPARE(stack["thumbnails"].toStringList().size(), 5);
        chat.removeAttachment(0);
        QVERIFY(chat.attachments().isEmpty());

        // At most the setting's frames.
        QSettings{}.setValue(videoFramesKey, 3);
        chat.attachFiles({clip});
        QTRY_COMPARE(chat.preparing(), 0);
        QSettings{}.remove(videoFramesKey);
        QCOMPARE(chat.attachments(), QStringList{"clip.mov, 3 frames"});
        chat.send("media");
        QTRY_COMPARE(chat.state(), QString("ready"));
        const Transcript &transcript{*chat.transcript()};
        // The frames, and the file as a link (as a terminal agent is given it).
        const QString media{transcript.items().at(rowOf(transcript, "agent")).text};
        QCOMPARE(media.count("image image/png"), 3);
        QVERIFY(media.endsWith("; link video/quicktime clip.mov"));
        // In the transcript, one stack.
        const QVariantList sent = transcript.items().at(rowOf(transcript, "user")).entries;
        QCOMPARE(sent.size(), 1);
        QCOMPARE(sent.constFirst().toMap()["count"].toInt(), 3);
        tabs.close(0);
    }

    void mentionsAndDropsFiles()
    {
        ChatTabs tabs{QUrl::fromLocalFile(m_folder.path())};
        tabs.open(0);
        Chat &chat{*tabs.currentChat()};
        QTRY_COMPARE(chat.state(), QString("ready"));

        // `@main`: the folder's files, by their path in it; one chosen attached.
        chat.findMentions("main");
        QCOMPARE(chat.mentions().size(), 1);
        const QVariantMap found{chat.mentions().at(0).toMap()};
        QCOMPARE(found.value("path").toString(), QString("src/main.cpp"));
        chat.mention(found.value("url").toUrl());
        QVERIFY(chat.mentions().isEmpty());
        QVERIFY(chat.attachments().contains("main.cpp"));

        // A file dropped that is not an image: a link too.
        chat.attachFiles({QUrl::fromLocalFile(m_folder.filePath("notes.txt"))});
        QVERIFY(chat.attachments().contains("notes.txt"));

        // Ask Agent with nothing selected: the composer asked for, then taken.
        tabs.ask();
        QVERIFY(tabs.focusAsked());
        tabs.focusTaken();
        QVERIFY(!tabs.focusAsked());
        tabs.close(0);
    }

    void followsTheAgent()
    {
        ChatTabs tabs{QUrl::fromLocalFile(m_folder.path())};
        tabs.open(0);
        Chat &chat{*tabs.currentChat()};
        QTRY_COMPARE(chat.state(), QString("ready"));
        m_host.previews.clear();

        // Off: nothing shown; the places kept for their links.
        tabs.setFollow(false);
        chat.send("follow");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QVERIFY(m_host.previews.isEmpty());
        const Transcript &transcript{*chat.transcript()};
        const QVariantMap place{transcript.items().at(rowOf(transcript, "tool")).locations.at(0).toMap()};
        QCOMPARE(place.value("path").toString(), m_folder.filePath("b.txt"));
        QCOMPARE(place.value("line").toInt(), 4);

        // On: each new place of the running call, not the settled one's again.
        tabs.setFollow(true);
        chat.send("follow");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(m_host.previews, QStringList({"a.txt:-1", "b.txt:4"}));
        tabs.setFollow(false);
        tabs.close(0);
    }

    void showsTheNewerUpdates()
    {
        ChatTabs tabs{QUrl::fromLocalFile(m_folder.path())};
        tabs.open(0);
        Chat &chat{*tabs.currentChat()};
        QTRY_COMPARE(chat.state(), QString("ready"));
        const Transcript &transcript{*chat.transcript()};
        const auto count{[&transcript](const QString &kind) {
            return std::ranges::count(transcript.items(), kind, &Transcript::Item::kind);
        }};

        // Plans by id: one replaced, one removed.
        chat.send("plans");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(count("plan"), 1);
        QCOMPARE(
            transcript.items().at(rowOf(transcript, "plan")).entries.at(0).toMap().value("content").toString(),
            QString("First, again")
        );

        chat.send("notice");
        QTRY_COMPARE(chat.state(), QString("ready"));
        const Transcript::Item &notice{transcript.items().at(rowOf(transcript, "notice"))};
        QCOMPARE(notice.text, QString("Rate limited"));
        QCOMPARE(notice.status, QString("warning"));
        QCOMPARE(notice.detail, QString("Retrying in 5 s"));

        chat.send("compact");
        QTRY_COMPARE(chat.state(), QString("ready"));
        const Transcript::Item &compaction{transcript.items().at(rowOf(transcript, "compaction"))};
        QCOMPARE(compaction.status, QString("completed"));
        QCOMPARE(compaction.detail, QString("Done so far"));

        // A subagent: its card, the message to it, its own conversation.
        chat.send("subagent");
        QTRY_COMPARE(chat.state(), QString("ready"));
        const Transcript::Item &subagent{transcript.items().at(rowOf(transcript, "subagent"))};
        QCOMPARE(subagent.title, QString("Explorer"));
        QCOMPARE(subagent.status, QString("idle"));
        const Transcript::Item &message{transcript.items().at(rowOf(transcript, "message"))};
        QCOMPARE(message.detail, QString("to"));
        QCOMPARE(chat.sessionName(message.session), QString("Explorer"));
        QCOMPARE(message.text, QString("Find the tests"));
        const Transcript *const child{chat.subagent("c1")};
        QVERIFY(child != nullptr);
        QCOMPARE(child->items().at(0).text, QString("Found them"));
        QVERIFY(std::ranges::none_of(transcript.items(), [](const Transcript::Item &item) {
            return item.text == "Found them";
        }));

        // A permission the agent gives up: closed, answered as cancelled.
        chat.send("cancelme");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "permission")).status, QString("cancelled"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "agent")).text, QString("cancelled: -32800"));
        tabs.close(0);
    }

    void loadsAPastSession()
    {
        ChatTabs tabs{QUrl::fromLocalFile(m_folder.path())};
        QCOMPARE(tabs.sessions().size(), 1);
        tabs.load("s1");
        Chat &chat{*tabs.currentChat()};
        QTRY_COMPARE(chat.state(), QString("ready"));
        const Transcript &transcript{*chat.transcript()};
        QCOMPARE(transcript.rowCount({}), 2);
        QCOMPARE(transcript.items().at(0).text, QString("earlier"));
        QCOMPARE(transcript.items().at(1).text, QString("an answer"));
        // Open already: its tab shown.
        tabs.open(0);
        QCOMPARE(tabs.current(), 1);
        tabs.load("s1");
        QCOMPARE(tabs.current(), 0);
        // Off the list; its tab stays.
        QSignalSpy changed{&tabs, &ChatTabs::sessionsChanged};
        tabs.forget("s1");
        QCOMPARE(changed.size(), 1);
        QVERIFY(tabs.sessions().isEmpty());
        QCOMPARE(tabs.rowCount({}), 2);
    }

    void sharesAnAgentsProcess()
    {
        ChatTabs tabs{QUrl::fromLocalFile(m_folder.path())};
        tabs.open(0);
        tabs.open(0);
        QCOMPARE(tabs.rowCount({}), 2);
        const Chat &first{*tabs.data(tabs.index(0), ChatTabs::ChatRole).value<Chat *>()};
        const Chat &second{*tabs.currentChat()};
        QCOMPARE(first.connection(), second.connection());
        QTRY_COMPARE(second.state(), QString("ready"));
        QTRY_COMPARE(first.state(), QString("ready"));
        tabs.close(1);
        QCOMPARE(tabs.current(), 0);
        QCOMPARE(tabs.currentChat()->state(), QString("ready"));
    }

    void answersFilesAndTerminals()
    {
        const QString file{m_folder.filePath("notes.txt")};
        {
            QFile writer{file};
            QVERIFY(writer.open(QIODevice::WriteOnly));
            writer.write("one\ntwo\nthree\n");
        }
        ChatTabs tabs{QUrl::fromLocalFile(m_folder.path())};
        tabs.open(0);
        Chat &chat{*tabs.currentChat()};
        QTRY_COMPARE(chat.state(), QString("ready"));
        const Transcript &transcript{*chat.transcript()};

        chat.send("read " + file);
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "agent")).text, QString("read: two\n"));

        // Reviewed: rejected, then accepted.
        QSettings{}.setValue("plugins/agents/settings/reviewEdits", true);
        chat.send("write " + file + " rejected");
        QTRY_VERIFY(rowOf(transcript, "edit") >= 0);
        auto edit{static_cast<qint32>(rowOf(transcript, "edit"))};
        QCOMPARE(transcript.items().at(edit).status, QString("pending"));
        QCOMPARE(transcript.items().at(edit).detail, QString("+1 \u22123"));
        chat.rejectEdit(edit);
        QTRY_COMPARE(chat.state(), QString("ready"));
        QVERIFY(transcript.items().at(rowOf(transcript, "agent")).text.startsWith("write: error"));
        chat.send("write " + file + " accepted");
        QTRY_COMPARE(transcript.items().at(rowOf(transcript, "edit")).status, QString("pending"));
        edit = static_cast<qint32>(rowOf(transcript, "edit"));
        chat.acceptEdit(edit);
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "agent")).text, QString("write: ok"));
        QFile reader{file};
        QVERIFY(reader.open(QIODevice::ReadOnly));
        QCOMPARE(reader.readAll(), QByteArray("accepted\n"));

        // Not reviewed: written at once.
        QSettings{}.setValue("plugins/agents/settings/reviewEdits", false);
        chat.send("write " + file + " direct");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "edit")).status, QString("accepted"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "agent")).text, QString("write: ok"));

        // Reviewed, but the session's mode writes without asking (yolo): written at once.
        QSettings{}.setValue("plugins/agents/settings/reviewEdits", true);
        chat.setOption(modesOption, "yolo");
        QTRY_COMPARE(chat.options().at(0).toMap().value("currentValue").toString(), QString("yolo"));
        chat.send("write " + file + " yolo");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "edit")).status, QString("accepted"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "agent")).text, QString("write: ok"));

        chat.send("terminal");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "agent")).text, QString("exit 0: one\ntwo\n"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "tool")).detail, QString("$ printf one\\ntwo\\n\none\ntwo\n"));
    }

    // docs/AGENTS.md, A13.
    void reviewsByChangeAndUndoesATurn()
    {
        const QString file{m_folder.filePath("turn.txt")};
        const auto read{[&file] {
            QFile reader{file};
            return reader.open(QIODevice::ReadOnly) ? QString::fromUtf8(reader.readAll()) : QString{};
        }};
        const auto write{[&file](const QByteArray &bytes) {
            QFile writer{file};
            QVERIFY(writer.open(QIODevice::WriteOnly));
            writer.write(bytes);
        }};
        write("before\n");
        ChatTabs tabs{QUrl::fromLocalFile(m_folder.path())};
        tabs.open(0);
        Chat &chat{*tabs.currentChat()};
        QTRY_COMPARE(chat.state(), QString("ready"));
        const Transcript &transcript{*chat.transcript()};

        // Half accepted in Kode's review: what it gives back written, the agent told the rest.
        QSettings{}.setValue("plugins/agents/settings/reviewEdits", true);
        chat.send("write " + file + " reviewed");
        QTRY_VERIFY(rowOf(transcript, "edit") >= 0);
        QTRY_COMPARE(transcript.items().at(rowOf(transcript, "edit")).status, QString("pending"));
        emit m_host.reviewCompleted(
            QUrl::fromLocalFile(file),
            "kept\n",
            {LineChange{.before = 0, .beforeCount = 1, .after = 0, .afterCount = 1}}
        );
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "edit")).status, QString("partial"));
        QVERIFY(transcript.items().at(rowOf(transcript, "agent")).text.startsWith("write: error"));
        QCOMPARE(read(), QString("kept\n"));

        // The turn undone: the file as before it.
        auto stats{static_cast<qint32>(rowOf(transcript, "stats"))};
        QCOMPARE(transcript.items().at(stats).status, QString("undoable"));
        chat.undoTurn(stats);
        QTRY_COMPARE(transcript.items().at(stats).status, QString("undone"));
        QCOMPARE(transcript.items().at(stats).detail, QString());
        QCOMPARE(read(), QString("before\n"));

        // A write and the agent's own edit in one turn, undone at once.
        QSettings{}.setValue("plugins/agents/settings/reviewEdits", false);
        const QString other{m_folder.filePath("other.txt")};
        {
            QFile writer{other};
            QVERIFY(writer.open(QIODevice::WriteOnly));
            writer.write("one two\n");
        }
        chat.send("edit " + other + " two three");
        QTRY_COMPARE(chat.state(), QString("ready"));
        stats = static_cast<qint32>(rowOf(transcript, "stats"));
        QCOMPARE(transcript.items().at(stats).status, QString("undoable"));
        chat.undoTurn(stats);
        QTRY_COMPARE(transcript.items().at(stats).status, QString("undone"));
        QFile reader{other};
        QVERIFY(reader.open(QIODevice::ReadOnly));
        QCOMPARE(reader.readAll(), QByteArray("one two\n"));
        reader.close();

        // A whole file written by the agent (no old text in its diff): put back, not trashed.
        chat.send("rewrite " + other + " all new");
        QTRY_COMPARE(chat.state(), QString("ready"));
        stats = static_cast<qint32>(rowOf(transcript, "stats"));
        QTRY_COMPARE(transcript.items().at(stats).status, QString("undoable"));
        chat.undoTurn(stats);
        QTRY_COMPARE(transcript.items().at(stats).status, QString("undone"));
        QVERIFY(reader.open(QIODevice::ReadOnly));
        QCOMPARE(reader.readAll(), QByteArray("one two\n"));
        reader.close();

        // Changed since the turn: left alone, listed.
        chat.send("write " + file + " direct");
        QTRY_COMPARE(chat.state(), QString("ready"));
        write("mine\n");
        stats = static_cast<qint32>(rowOf(transcript, "stats"));
        chat.undoTurn(stats);
        QTRY_COMPARE(transcript.items().at(stats).status, QString("undone"));
        QVERIFY(transcript.items().at(stats).detail.contains("turn.txt"));
        QCOMPARE(read(), QString("mine\n"));
        // A turn without edits: nothing to undo.
        chat.send("hi");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(transcript.items().at(rowOf(transcript, "stats")).status, QString());
    }

    // docs/AGENTS.md, A14: a turn's end told while the user is elsewhere.
    void tellsATurnsEndWhenNotWatched()
    {
        Chats chats;
        ChatTabs &tabs{*chats.at(QUrl::fromLocalFile(m_folder.path()))};
        tabs.open(0);
        Chat &chat{*tabs.currentChat()};
        QTRY_COMPARE(chat.state(), QString("ready"));
        m_host.notified.clear();

        chat.setWatched(true);
        chat.send("hi");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QVERIFY(m_host.notified.isEmpty());

        chat.setWatched(false);
        chat.send("hi");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(m_host.notified.size(), 1);
        QCOMPARE(m_host.notified.at(0).at(0), QString("Stand-in finished"));
        QCOMPARE(m_host.notified.at(0).at(2), chat.notificationTag());
        // Clicked: its folder, its tab made current.
        tabs.open(0);
        QCOMPARE(tabs.current(), 1);
        QCOMPARE(chats.activate(chat.notificationTag()), QUrl::fromLocalFile(m_folder.path()));
        QCOMPARE(tabs.current(), 0);
        QVERIFY(chats.activate("other|x").isEmpty());

        // Asked for a permission while elsewhere: told at once, then the turn's end.
        m_host.notified.clear();
        const Transcript &transcript{*chat.transcript()};
        chat.send("permission");
        QTRY_VERIFY(rowOf(transcript, "permission") >= 0);
        QCOMPARE(m_host.notified.size(), 1);
        QCOMPARE(m_host.notified.at(0).at(0), QString("Stand-in asks for permission"));
        QCOMPARE(m_host.notified.at(0).at(1), QString("Edit notes.txt"));
        chat.answerPermission(static_cast<qint32>(rowOf(transcript, "permission")), "allow", "Allow");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(m_host.notified.size(), 2);
    }

    // A14: prompts sent during a turn wait, then go in order; a Stop keeps them.
    void queuesPrompts()
    {
        ChatTabs tabs{QUrl::fromLocalFile(m_folder.path())};
        tabs.open(0);
        Chat &chat{*tabs.currentChat()};
        QTRY_COMPARE(chat.state(), QString("ready"));
        const Transcript &transcript{*chat.transcript()};
        const auto prompts{[&transcript] {
            QStringList texts;
            for (const auto &item : transcript.items()) {
                if (item.kind == "user") {
                    texts.append(item.text);
                }
            }
            return texts;
        }};

        chat.send("permission");
        QTRY_VERIFY(rowOf(transcript, "permission") >= 0);
        chat.send("first");
        chat.send("second");
        chat.send("third");
        QCOMPARE(chat.queued(), QStringList({"first", "second", "third"}));
        chat.editQueued(1, "second, edited");
        chat.editQueued(2, " ");
        QCOMPARE(chat.queued(), QStringList({"first", "second, edited"}));
        chat.answerPermission(static_cast<qint32>(rowOf(transcript, "permission")), "allow", "Allow");
        QTRY_COMPARE(prompts(), QStringList({"permission", "first", "second, edited"}));
        QTRY_COMPARE(chat.state(), QString("ready"));
        QVERIFY(chat.queued().isEmpty());

        chat.send("slow");
        QTRY_COMPARE(chat.state(), QString("busy"));
        chat.send("after");
        chat.cancel();
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(chat.queued(), QStringList({"after"}));
        chat.sendQueued(0);
        QTRY_COMPARE(prompts().last(), QString("after"));
        QVERIFY(chat.queued().isEmpty());
    }

    // A15: a binary distribution downloaded, checked, extracted and started; a bad checksum
    // refused, keeping what was there; a new version replacing the old one.
    void downloadsABinaryAgent()
    {
        QTemporaryDir source;
        QVERIFY(QDir{source.path()}.mkpath("pkg/bin"));
        QVERIFY(QFile::copy(STANDIN, source.filePath("pkg/bin/standin")));
        const QString archive{source.filePath("standin.tar.gz")};
        QProcess tar;
        tar.start("/usr/bin/tar", {"-czf", archive, "-C", source.filePath("pkg"), "bin"});
        QVERIFY(tar.waitForFinished() && tar.exitCode() == 0);
        QFile packed{archive};
        QVERIFY(packed.open(QIODevice::ReadOnly));
        const QString sum{QCryptographicHash::hash(packed.readAll(), QCryptographicHash::Sha256).toHex()};
        const auto publish{[&archive](const QString &version, const QString &checksum) {
            const QJsonObject build{
                {"archive", QUrl::fromLocalFile(archive).toString()},
                {"cmd", "./bin/standin"},
                {"sha256", checksum}
            };
            const QJsonObject registry{
                {"version", "1"},
                {"agents",
                 QJsonArray{QJsonObject{
                     {"id", "standin-binary"},
                     {"name", "Stand-in Binary"},
                     {"version", version},
                     {"distribution",
                      QJsonObject{{"binary", QJsonObject{{"darwin-aarch64", build}, {"darwin-x86_64", build}}}}},
                 }}},
            };
            QDir{}.mkpath(QFileInfo{registryCacheFile()}.path());
            QFile file{registryCacheFile()};
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(QJsonDocument{registry}.toJson());
        }};
        const QString binaries{
            QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/plugins/agents/binaries/standin-binary"
        };
        QDir{binaries}.removeRecursively();
        const auto opened{[](const QTemporaryDir &folder) {
            auto tabs{std::make_unique<ChatTabs>(QUrl::fromLocalFile(folder.path()))};
            tabs->open(5);
            return tabs;
        }};

        publish("1.0", sum);
        const QTemporaryDir first;
        const auto tabs{opened(first)};
        QTRY_VERIFY_WITH_TIMEOUT(tabs->currentChat()->state() != "starting", 15000);
        QCOMPARE(tabs->currentChat()->error(), QString{});
        QCOMPARE(tabs->currentChat()->state(), QString("ready"));
        QVERIFY(QFileInfo{binaries + "/1.0/bin/standin"}.isExecutable());

        publish("2.0", QString(64, '0'));
        const QTemporaryDir second;
        const auto refused{opened(second)};
        QTRY_COMPARE_WITH_TIMEOUT(refused->currentChat()->state(), QString("failed"), 15000);
        QVERIFY2(refused->currentChat()->error().contains("checksum"), qPrintable(refused->currentChat()->error()));
        QVERIFY(QFileInfo::exists(binaries + "/1.0"));
        QCOMPARE(QDir{binaries}.entryList(QDir::Dirs | QDir::NoDotAndDotDot), QStringList{"1.0"});

        publish("3.0", sum);
        const QTemporaryDir third;
        const auto updated{opened(third)};
        QTRY_COMPARE_WITH_TIMEOUT(updated->currentChat()->state(), QString("ready"), 15000);
        QCOMPARE(QDir{binaries}.entryList(QDir::Dirs | QDir::NoDotAndDotDot), QStringList{"3.0"});

        // Its npx missing: the binary build instead, with the build's arguments.
        const QTemporaryDir fourth;
        auto runner{std::make_unique<ChatTabs>(QUrl::fromLocalFile(fourth.path()))};
        runner->open(6);
        QTRY_COMPARE_WITH_TIMEOUT(runner->currentChat()->state(), QString("ready"), 15000);
        QCOMPARE(runner->currentChat()->agentName(), QString("No npx"));
        QDir{binaries}.removeRecursively();
    }

    void saysWhyAnAgentDidNotStart()
    {
        ChatTabs tabs{QUrl::fromLocalFile(m_folder.path())};
        tabs.open(1);
        QTRY_COMPARE(tabs.currentChat()->state(), QString("failed"));
        QVERIFY(!tabs.currentChat()->error().isEmpty());
    }

    // docs/AGENTS.md, A5.
    void managesTheAgentsSessions()
    {
        const auto session{[](const ChatTabs &tabs, const QString &id) {
            const QVariantList sessions(tabs.sessions());
            const auto found{std::ranges::find_if(sessions, [&id](const QVariant &value) {
                return value.toMap().value("id").toString() == id;
            })};
            return found == sessions.end() ? QVariantMap{} : found->toMap();
        }};
        const auto lastAgentText{[](const Chat &chat) {
            const Transcript &transcript{*const_cast<Chat &>(chat).transcript()};
            return transcript.items().at(rowOf(transcript, "agent")).text;
        }};
        ChatTabs tabs{QUrl::fromLocalFile(m_listerFolder.path())};
        // An agent that does not list: the plugin's own sessions alone, none here.
        tabs.browse(0);
        QTRY_COMPARE(tabs.browsingState(), QString("ready"));
        QVERIFY(tabs.agentSessions().isEmpty());
        tabs.browse(1);
        QTRY_COMPARE(tabs.browsingState(), QString("failed"));
        QVERIFY(!tabs.browsingError().isEmpty());

        // Picked: started and its sessions listed (two pages), nothing opened yet.
        tabs.browse(2);
        QCOMPARE(tabs.browsingName(), QString("Lister"));
        QTRY_COMPARE(tabs.browsingState(), QString("ready"));
        QCOMPARE(tabs.rowCount({}), 0);
        QCOMPARE(tabs.agentSessions().size(), 2);
        QCOMPARE(session(tabs, "past-b").value("title").toString(), QString("Beta"));
        QCOMPARE(session(tabs, "past-a").value("title").toString(), QString("Alpha"));
        QVERIFY(session(tabs, "past-a").value("listed").toBool());
        QVERIFY(session(tabs, "past-a").value("deletable").toBool());
        // A new one: in a tab, on the agent already started.
        tabs.open(2);
        QCOMPARE(tabs.browsing(), -1);
        QCOMPARE(tabs.current(), 0);
        Chat &chat{*tabs.currentChat()};
        QTRY_COMPARE(chat.state(), QString("ready"));

        chat.send("log");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(lastAgentText(chat), QString("system: Be brief"));

        // Renamed on the agent, as it stored it; the agent's own title no longer replaces it.
        chat.rename("  A very long title ");
        QTRY_COMPARE(chat.title(), QString("A very lon"));
        chat.send("hi");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(chat.title(), QString("A very lon"));
        tabs.browse(2);
        QTRY_COMPARE(tabs.browsingState(), QString("ready"));
        QCOMPARE(tabs.agentSessions().constFirst().toMap().value("id").toString(), QString("s1"));
        QCOMPARE(session(tabs, "s1").value("title").toString(), QString("A very lon"));
        QVERIFY(session(tabs, "s1").value("named").toBool());

        // Loaded, with its history, though the agent resumes too.
        tabs.load("past-a");
        QCOMPARE(tabs.current(), 1);
        Chat &loaded{*tabs.currentChat()};
        QTRY_COMPARE(loaded.state(), QString("ready"));
        QCOMPARE(loaded.title(), QString("Alpha"));
        QCOMPARE(loaded.transcript()->rowCount({}), 2);
        QCOMPARE(loaded.transcript()->items().at(0).text, QString("earlier"));

        // Deleted on the agent.
        tabs.remove("past-b");
        QTRY_VERIFY(session(tabs, "past-b").isEmpty());

        // Closed on the agent; its process stays for the other tab.
        tabs.close(1);
        chat.send("log");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QCOMPARE(
            lastAgentText(chat),
            QString("system: Be brief; system: Be brief; loaded past-a; deleted past-b; closed past-a")
        );

        // Off the list, though the agent still lists it.
        tabs.forget("past-a");
        QVERIFY(session(tabs, "past-a").isEmpty());
        tabs.browse(2);
        QTRY_COMPARE(tabs.browsingState(), QString("ready"));
        QVERIFY(session(tabs, "past-a").isEmpty());
        tabs.stopBrowsing();
        QCOMPARE(tabs.browsing(), -1);
        QCOMPARE(session(tabs, "s1").value("title").toString(), QString("A very lon"));
    }

    void givesMcpServers()
    {
        QList<McpServer> servers{
            McpServer{.name = "files", .command = "/bin/files", .arguments = "--root ."},
            McpServer{
                .name = "web",
                .type = "http",
                .url = "https://example.com/mcp",
                .headers = {{.name = "X-Key", .value = "k"}}
            },
            McpServer{.name = "stream", .type = "sse", .url = "https://example.com/sse"},
            McpServer{.name = "theirs", .command = "/bin/theirs", .agents = {"Nobody"}},
        };
        QSettings{}.setValue(mcpServersKey, mcpServersToJson(servers));
        ChatTabs tabs{QUrl::fromLocalFile(m_listerFolder.path())};
        tabs.browse(2);
        QTRY_COMPARE(tabs.browsingState(), QString("ready"));
        tabs.open(2);
        Chat &chat{*tabs.currentChat()};
        QTRY_COMPARE(chat.state(), QString("ready"));
        const Transcript &transcript{*chat.transcript()};
        // sse where the agent takes http alone: left out, told.
        QVERIFY(transcript.items().at(rowOf(transcript, "notice")).text.contains("stream left out"));
        chat.send("log");
        QTRY_COMPARE(chat.state(), QString("ready"));
        QVERIFY(transcript.items()
                    .at(rowOf(transcript, "agent"))
                    .text.contains("mcp: files stdio /bin/files, web http https://example.com/mcp k"));
        QSettings{}.remove(mcpServersKey);
        tabs.close(0);
    }

    void resumesWhereItCannotLoad()
    {
        ChatTabs tabs{QUrl::fromLocalFile(m_listerFolder.path())};
        tabs.browse(3);
        QTRY_COMPARE(tabs.browsingState(), QString("ready"));
        tabs.load("past-b");
        Chat &resumed{*tabs.currentChat()};
        QTRY_COMPARE(resumed.state(), QString("ready"));
        QCOMPARE(resumed.transcript()->rowCount({}), 1);
        QVERIFY(resumed.transcript()->items().at(0).text.startsWith("Resumed"));
        resumed.send("log");
        QTRY_COMPARE(resumed.state(), QString("ready"));
        QCOMPARE(
            resumed.transcript()->items().at(rowOf(*resumed.transcript(), "agent")).text,
            QString("resumed past-b")
        );
    }

    // docs/AGENTS.md, A6.
    void signsIn()
    {
        ChatTabs tabs{QUrl::fromLocalFile(m_folder.path())};
        tabs.browse(4);
        QTRY_COMPARE(tabs.browsingAuthState(), QString("unauthenticated"));
        QCOMPARE(tabs.browsingSignInMethods().size(), 2);
        QVERIFY(tabs.browsingSignInMethods().at(0).toMap().value("terminal").toBool());
        QVERIFY(!tabs.browsingCanSignOut());

        // A session asks first; signed in the agent's way, it opens.
        tabs.open(4);
        Chat &chat{*tabs.currentChat()};
        QTRY_COMPARE(chat.state(), QString("authenticate"));
        chat.authenticate("key");
        QTRY_COMPARE(chat.state(), QString("ready"));

        tabs.browse(4);
        QTRY_COMPARE(tabs.browsingAuthState(), QString("authenticated"));
        QCOMPARE(tabs.browsingAccount(), QString("Stand-in Pro · me@example.com"));
        QVERIFY(tabs.browsingCanSignOut());
        tabs.signOut();
        QTRY_COMPARE(tabs.browsingAuthState(), QString("unauthenticated"));
        QVERIFY(!QFile::exists(authFile()));
    }

    // In a terminal: a tab of Konsoll's where that plugin is installed (Workspace.runCommand()).
    void signsInInKonsollsTerminal()
    {
        ChatTabs tabs{QUrl::fromLocalFile(m_folder.path())};
        tabs.open(4);
        Chat &chat{*tabs.currentChat()};
        QTRY_COMPARE(chat.state(), QString("authenticate"));
        chat.authenticate("login");
        QCOMPARE(chat.state(), QString("signingIn"));
        QCOMPARE(m_host.ran, QString("konsoll.run"));
        QVERIFY(m_host.ranOn.toLocalFile().endsWith(".command"));
        QVERIFY(QFile::remove(m_host.ranOn.toLocalFile()));
    }

    // The script a terminal runs for a sign-in: the agent's program with the method's arguments
    // and environment, in the folder.
    void runsATerminalSignIn()
    {
        const QString script{signInScript(TerminalCommand{
            .folder = m_folder.path(),
            .destination = {},
            .port = {},
            .program = STANDIN,
            .arguments = {"--auth", "--login"},
            .environment = {{"STANDIN_AUTH_FILE", authFile()}, {"STANDIN_HOW", "it's a terminal"}},
            .title = "Sign in",
            .doneText = "Done",
            .closeText = "Press Return",
        })};
        QTemporaryDir scripts;
        const QString path{scripts.filePath("sign-in.command")};
        QFile file{path};
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(script.toUtf8());
        file.close();
        QProcess sh;
        sh.setEnvironment(QProcess::systemEnvironment() << "TERM=dumb");
        sh.start("/bin/sh", {path});
        QVERIFY(sh.waitForFinished(5000));
        QCOMPARE(sh.exitCode(), 0);
        const QString output{QString::fromUtf8(sh.readAllStandardOutput())};
        QVERIFY2(output.contains("signed in with it's a terminal"), qPrintable(output));
        QVERIFY(output.contains("Done"));
        QVERIFY(QFile::exists(authFile()));
        // It removed itself.
        QVERIFY(!QFile::exists(path));
        QFile::remove(authFile());
    }

private:
    [[nodiscard]] QString authFile() const { return m_settings.filePath("signed-in"); }

    QTemporaryDir m_listerFolder;
    FakeHost m_host;
    QTemporaryDir m_settings;
    QTemporaryDir m_folder;
};

QTEST_MAIN(TstChat)
#include "tst_chat.moc"
