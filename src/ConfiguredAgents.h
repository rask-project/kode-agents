#pragma once

#include "AgentConfig.h"

#include <QAbstractListModel>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode::plugins::agents
{

// The agents the user configured (docs/AGENTS.md, stage A1), in the plugin's
// settings: Settings > Plugins > Agents lists them. One is edited at a time
// as a draft — a new one (Add) or a copy of a row — kept only when saved.
class ConfiguredAgents : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool editing READ isEditing NOTIFY editingChanged)
    // The row the draft came from; -1 for a new agent.
    Q_PROPERTY(qint32 editedRow READ editedRow NOTIFY editingChanged)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY draftChanged)
    Q_PROPERTY(QString templateId READ templateId NOTIFY draftChanged)
    Q_PROPERTY(QString iconUrl READ iconUrl NOTIFY draftChanged)
    Q_PROPERTY(QString executable READ executable WRITE setExecutable NOTIFY draftChanged)
    Q_PROPERTY(QString arguments READ arguments WRITE setArguments NOTIFY draftChanged)
    Q_PROPERTY(QStringList environment READ environment NOTIFY draftChanged)
    // The draft has what an agent needs: a name and an executable.
    Q_PROPERTY(bool savable READ isSavable NOTIFY draftChanged)
public:
    enum Role : quint16 {
        NameRole = Qt::UserRole + 1,
        IconUrlRole,
        ExecutableRole,
    };

    explicit ConfiguredAgents(QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] bool isEditing() const noexcept { return m_editing; }
    [[nodiscard]] qint32 editedRow() const noexcept { return m_editedRow; }
    [[nodiscard]] QString name() const { return m_draft.name; }
    [[nodiscard]] QString templateId() const { return m_draft.templateId; }
    [[nodiscard]] QString iconUrl() const { return m_draft.iconUrl; }
    [[nodiscard]] QString executable() const { return m_draft.executable; }
    [[nodiscard]] QString arguments() const { return m_draft.arguments; }
    [[nodiscard]] QStringList environment() const { return m_draft.environment; }
    [[nodiscard]] bool isSavable() const;

    void setName(const QString &name);
    void setExecutable(const QString &executable);
    void setArguments(const QString &arguments);

    // A draft for a new <Custom> agent.
    Q_INVOKABLE void add();
    // A draft from the row.
    Q_INVOKABLE void edit(qint32 row);
    // Fill the draft from the registry's entry (AgentRegistry.templateOf()),
    // or make it <Custom> again (an empty map), keeping what was typed.
    Q_INVOKABLE void applyTemplate(const QVariantMap &entry);
    Q_INVOKABLE void setExecutableFile(const QUrl &file);
    // One NAME=value a line, blank lines left out.
    Q_INVOKABLE void setEnvironmentText(const QString &lines);
    // Keep the draft (a new row, or over the one it came from) and stop editing.
    Q_INVOKABLE void save();
    Q_INVOKABLE void cancel();
    // Remove the row the draft came from and stop editing.
    Q_INVOKABLE void removeEdited();

signals:
    void editingChanged();
    void draftChanged();

private:
    void startEditing(qint32 row, AgentConfig draft);
    void stopEditing();
    void store() const;

    QList<AgentConfig> m_agents;
    AgentConfig m_draft;
    qint32 m_editedRow{-1};
    bool m_editing{false};
};

} // namespace kode::plugins::agents
