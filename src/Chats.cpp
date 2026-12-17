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
        connect(tabs.get(), &ChatTabs::workingChanged, this, &Chats::workingChanged);
    }
    return tabs.get();
}

QUrl Chats::activate(const QString &tag)
{
    using namespace Qt::StringLiterals;
    const qsizetype first{tag.indexOf(u'|')};
    const qsizetype last{tag.lastIndexOf(u'|')};
    if (!tag.startsWith(u"agents|"_s) || last <= first) {
        return {};
    }
    const QString folder{tag.sliced(first + 1, last - first - 1)};
    const auto found{m_tabs.find(folder)};
    if (found == m_tabs.end()) {
        return {};
    }
    found->second->load(tag.sliced(last + 1));
    return QUrl{folder};
}

QStringList Chats::working() const
{
    QStringList lines;
    for (const auto &[folder, tabs] : m_tabs) {
        const QString name{QUrl{folder}.fileName()};
        for (const QString &agent : tabs->working()) {
            lines.emplace_back(tr("%1 is working in “%2”").arg(agent, name));
        }
    }
    return lines;
}

} // namespace kode::plugins::agents
