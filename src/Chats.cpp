#include "Chats.h"

#include <QJSEngine>

namespace kode::plugins::agents
{

Chats::Chats(QObject *parent) : QObject{parent} {}

Chats::~Chats() = default;

ChatTabs *Chats::at(const QUrl &folder)
{
    std::unique_ptr<ChatTabs> &tabs{m_tabs[folder.toString()]};
    if (tabs == nullptr) {
        tabs = std::make_unique<ChatTabs>(folder);
        // Ours: QML would collect what an invokable returns.
        QJSEngine::setObjectOwnership(tabs.get(), QJSEngine::CppOwnership);
    }
    return tabs.get();
}

} // namespace kode::plugins::agents
