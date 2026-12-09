#pragma once

#include "Chat.h"

#include <QObject>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

#include <map>
#include <memory>

namespace kode::plugins::agents
{

// Each folder's conversation (docs/AGENTS.md, stage A2), made when its page
// first asks: the Agent page is made while it shows, the conversation and
// its agent outlive it.
class Chats : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    explicit Chats(QObject *parent = nullptr);
    ~Chats() override;
    Chats(const Chats &) = delete;
    Chats &operator=(const Chats &) = delete;
    Chats(Chats &&) = delete;
    Chats &operator=(Chats &&) = delete;

    [[nodiscard]] Q_INVOKABLE kode::plugins::agents::Chat *at(const QUrl &folder);

private:
    std::map<QString, std::unique_ptr<Chat>> m_chats;
};

} // namespace kode::plugins::agents
