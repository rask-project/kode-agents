#include "Chats.h"

#include <QJSEngine>

namespace kode::plugins::agents
{

Chats::Chats(QObject *parent) : QObject{parent} {}

Chats::~Chats() = default;

Chat *Chats::at(const QUrl &folder)
{
    std::unique_ptr<Chat> &chat{m_chats[folder.toString()]};
    if (chat == nullptr) {
        chat = std::make_unique<Chat>(folder);
        // Ours: QML would collect what an invokable returns.
        QJSEngine::setObjectOwnership(chat.get(), QJSEngine::CppOwnership);
    }
    return chat.get();
}

} // namespace kode::plugins::agents
