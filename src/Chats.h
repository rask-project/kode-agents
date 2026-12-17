#pragma once

#include "ChatTabs.h"

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

#include <map>
#include <memory>

namespace kode::plugins::agents
{

// Each folder's sessions (docs/AGENTS.md, stage A2), made when its page
// first asks: the Agent page is made while it shows, the sessions and their
// agents outlive it.
class Chats : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The sessions whose turn is under way, a line each: what quitting Kode would end.
    Q_PROPERTY(QStringList working READ working NOTIFY workingChanged)
public:
    explicit Chats(QObject *parent = nullptr);
    ~Chats() override;
    Chats(const Chats &) = delete;
    Chats &operator=(const Chats &) = delete;
    Chats(Chats &&) = delete;
    Chats &operator=(Chats &&) = delete;

    [[nodiscard]] Q_INVOKABLE kode::plugins::agents::ChatTabs *at(const QUrl &folder);
    // A notification of a session clicked (A14, Chat::notificationTag()): its tab made current;
    // its folder, empty when the tag is not one of a session.
    Q_INVOKABLE QUrl activate(const QString &tag);
    [[nodiscard]] QStringList working() const;

signals:
    void workingChanged();

private:
    std::map<QString, std::unique_ptr<ChatTabs>> m_tabs;
};

} // namespace kode::plugins::agents
