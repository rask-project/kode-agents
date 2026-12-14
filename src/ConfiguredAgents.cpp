#include "ConfiguredAgents.h"

#include "Media.h"

#include <Kode/Sdk/Process.h>

#include <QSettings>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

// Typing pauses this long before the executable is looked for.
constexpr qint32 kCheckDelayMs{400};

} // namespace

ConfiguredAgents::ConfiguredAgents(QObject *parent)
    : QAbstractListModel{parent}
    , m_agents{agentsFromJson(QSettings{}.value(agentsKey).toString())}
{
    m_checkTimer.setSingleShot(true);
    m_checkTimer.setInterval(kCheckDelayMs);
    connect(&m_checkTimer, &QTimer::timeout, this, &ConfiguredAgents::checkExecutable);
}

ConfiguredAgents::~ConfiguredAgents() = default;

int ConfiguredAgents::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_agents.size());
}

QVariant ConfiguredAgents::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_agents.size()) {
        return {};
    }
    const AgentConfig &agent{m_agents.at(index.row())};
    switch (role) {
    case NameRole:
        return agent.name;
    case IconUrlRole:
        return agent.iconUrl;
    case ExecutableRole:
        return agent.download ? tr("Downloaded by Kode") : agent.executable;
    case DownloadRole:
        return agent.download;
    default:
        return {};
    }
}

QHash<int, QByteArray> ConfiguredAgents::roleNames() const
{
    static const QHash<int, QByteArray> names{
        {NameRole, "name"},
        {IconUrlRole, "iconUrl"},
        {ExecutableRole, "executable"},
        {DownloadRole, "download"},
    };
    return names;
}

bool ConfiguredAgents::isSavable() const
{
    return !m_draft.name.trimmed().isEmpty() && (m_draft.download || !m_draft.executable.trimmed().isEmpty());
}

QString ConfiguredAgents::executableStatus() const
{
    switch (m_check) {
    case Check::Looking:
        return tr("Looking for it…");
    case Check::Found:
        return tr("Found");
    case Check::Missing:
        return m_checkError.isEmpty() ? tr("Not found") : m_checkError;
    case Check::None:
        break;
    }
    return {};
}

void ConfiguredAgents::setName(const QString &name)
{
    if (m_draft.name != name) {
        m_draft.name = name;
        emit draftChanged();
    }
}

void ConfiguredAgents::setExecutable(const QString &executable)
{
    if (m_draft.executable != executable) {
        m_draft.executable = executable;
        emit draftChanged();
        m_checkTimer.start();
    }
}

void ConfiguredAgents::setArguments(const QString &arguments)
{
    if (m_draft.arguments != arguments) {
        m_draft.arguments = arguments;
        emit draftChanged();
    }
}

void ConfiguredAgents::add()
{
    startEditing(-1, AgentConfig{});
}

void ConfiguredAgents::edit(qint32 row)
{
    if (row >= 0 && row < m_agents.size()) {
        startEditing(row, m_agents.at(row));
    }
}

void ConfiguredAgents::setInstructions(const QString &instructions)
{
    if (m_draft.instructions != instructions) {
        m_draft.instructions = instructions;
        emit draftChanged();
    }
}

void ConfiguredAgents::applyTemplate(const QVariantMap &entry)
{
    if (entry.isEmpty()) {
        m_draft.templateId.clear();
        m_draft.iconUrl.clear();
    } else {
        AgentConfig filled{fromTemplate(Agent{
            .id = entry.value(u"id"_s).toString(),
            .name = entry.value(u"name"_s).toString(),
            .version = {},
            .description = {},
            .repository = {},
            .iconUrl = entry.value(u"iconUrl"_s).toString(),
            .program = entry.value(u"program"_s).toString(),
            .arguments = entry.value(u"arguments"_s).toStringList(),
        })};
        filled.download = entry.value(u"download"_s).toBool();
        if (filled.download) {
            filled.environment = entry.value(u"environment"_s).toStringList();
        } else {
            filled.environment = std::move(m_draft.environment);
        }
        filled.instructions = std::move(m_draft.instructions);
        m_draft = std::move(filled);
    }
    emit draftChanged();
    checkExecutable();
}

void ConfiguredAgents::setExecutableFile(const QUrl &file)
{
    setExecutable(file.toLocalFile());
}

void ConfiguredAgents::setEnvironmentText(const QString &lines)
{
    QStringList environment;
    for (const QString &line : lines.split(u'\n')) {
        if (const QString trimmed{line.trimmed()}; !trimmed.isEmpty()) {
            environment.append(trimmed);
        }
    }
    if (m_draft.environment != environment) {
        m_draft.environment = std::move(environment);
        emit draftChanged();
    }
}

void ConfiguredAgents::save()
{
    if (!m_editing || !isSavable()) {
        return;
    }
    m_draft.name = m_draft.name.trimmed();
    m_draft.executable = m_draft.executable.trimmed();
    m_draft.instructions = m_draft.instructions.trimmed();
    if (m_editedRow >= 0 && m_editedRow < m_agents.size()) {
        m_agents[m_editedRow] = m_draft;
        const QModelIndex at{index(m_editedRow)};
        emit dataChanged(at, at);
    } else {
        const auto row{static_cast<qint32>(m_agents.size())};
        beginInsertRows({}, row, row);
        m_agents.append(m_draft);
        endInsertRows();
    }
    store();
    stopEditing();
}

void ConfiguredAgents::cancel()
{
    stopEditing();
}

void ConfiguredAgents::removeEdited()
{
    if (m_editedRow >= 0 && m_editedRow < m_agents.size()) {
        beginRemoveRows({}, m_editedRow, m_editedRow);
        m_agents.removeAt(m_editedRow);
        endRemoveRows();
        store();
    }
    stopEditing();
}

void ConfiguredAgents::startEditing(qint32 row, AgentConfig draft)
{
    m_draft = std::move(draft);
    m_editedRow = row;
    m_editing = true;
    emit editingChanged();
    emit draftChanged();
    checkExecutable();
}

void ConfiguredAgents::stopEditing()
{
    m_draft = {};
    m_editedRow = -1;
    m_editing = false;
    m_checkTimer.stop();
    m_checkRun.reset();
    setCheck(Check::None);
    emit editingChanged();
    emit draftChanged();
}

void ConfiguredAgents::checkExecutable()
{
    m_checkTimer.stop();
    m_checkRun.reset();
    const QString program{m_draft.executable.trimmed()};
    if (program.isEmpty() || m_draft.download) {
        setCheck(Check::None);
        return;
    }
    m_checkRun = std::make_unique<sdk::Process>();
    m_checkRun->setProgram(program);
    connect(m_checkRun.get(), &sdk::Process::started, this, [this]() {
        setCheck(Check::Found);
        m_checkRun->terminate();
    });
    connect(m_checkRun.get(), &sdk::Process::finished, this, [this]() {
        if (m_check == Check::Looking) {
            m_checkError = m_checkRun->error();
            setCheck(Check::Missing);
        }
    });
    setCheck(Check::Looking);
    m_checkRun->start();
}

void ConfiguredAgents::setCheck(Check check)
{
    if (check != Check::Missing) {
        m_checkError.clear();
    }
    m_check = check;
    emit executableStatusChanged();
}

void ConfiguredAgents::store() const
{
    QSettings{}.setValue(agentsKey, agentsToJson(m_agents));
}

bool ConfiguredAgents::reviewEdits() const
{
    return QSettings{}.value(reviewEditsKey, true).toBool();
}

void ConfiguredAgents::setReviewEdits(bool review)
{
    if (review == reviewEdits()) {
        return;
    }
    QSettings{}.setValue(reviewEditsKey, review);
    emit reviewEditsChanged();
}

qint32 ConfiguredAgents::videoFrames() const
{
    return std::clamp(QSettings{}.value(videoFramesKey, kVideoFrames).toInt(), 1, kMaxVideoFrames);
}

void ConfiguredAgents::setVideoFrames(qint32 frames)
{
    frames = std::clamp(frames, 1, kMaxVideoFrames);
    if (frames == videoFrames()) {
        return;
    }
    QSettings{}.setValue(videoFramesKey, frames);
    emit videoFramesChanged();
}

} // namespace kode::plugins::agents
