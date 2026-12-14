#include "PromptContext.h"

#include <QJsonObject>
#include <QObject>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{

namespace
{

QJsonObject textBlock(const QString &text)
{
    return {{u"type"_s, u"text"_s}, {u"text"_s, text}};
}

QJsonObject resourceBlock(const QString &uri, const QString &text)
{
    return {
        {u"type"_s, u"resource"_s},
        {u"resource"_s, QJsonObject{{u"uri"_s, uri}, {u"mimeType"_s, u"text/plain"_s}, {u"text"_s, text}}},
    };
}

QString lines(const Attachment &attachment)
{
    return attachment.firstLine == attachment.lastLine
               ? QString::number(attachment.firstLine)
               : QString::number(attachment.firstLine) + u"–"_s + QString::number(attachment.lastLine);
}

QJsonObject
blockOf(const Attachment &attachment, bool embedded, const std::function<QString(const QUrl &)> &documentText)
{
    const QString uri{agentUri(attachment.url)};
    switch (attachment.kind) {
    case Attachment::Kind::Document:
        if (embedded) {
            return resourceBlock(uri, documentText(attachment.url));
        }
        return {{u"type"_s, u"resource_link"_s}, {u"uri"_s, uri}, {u"name"_s, attachment.name}};
    case Attachment::Kind::Selection:
        if (embedded) {
            const QString range{
                u"#L"_s + QString::number(attachment.firstLine) + u"-L"_s + QString::number(attachment.lastLine)
            };
            return resourceBlock(uri + range, attachment.text);
        }
        return textBlock(u"%1, lines %2:\n```\n%3\n```"_s.arg(QUrl{uri}.path(), lines(attachment), attachment.text));
    case Attachment::Kind::Problems:
        return textBlock(u"Problems in %1:\n%2"_s.arg(QUrl{uri}.path(), attachment.text));
    case Attachment::Kind::InView:
        return {{u"type"_s, u"resource_link"_s}, {u"uri"_s, uri}, {u"name"_s, attachment.name}};
    case Attachment::Kind::Video:
        return {
            {u"type"_s, u"resource_link"_s},
            {u"uri"_s, uri},
            {u"name"_s, attachment.name},
            {u"mimeType"_s, attachment.mimeType},
        };
    case Attachment::Kind::Image:
    case Attachment::Kind::Audio:
        return {
            {u"type"_s, attachment.kind == Attachment::Kind::Image ? u"image"_s : u"audio"_s},
            {u"mimeType"_s, attachment.mimeType},
            {u"data"_s, QString::fromLatin1(attachment.data)},
        };
    }
    return {};
}

} // namespace

QString agentUri(const QUrl &url)
{
    if (url.isLocalFile() || url.scheme() != u"ssh"_s) {
        return url.toString();
    }
    return QUrl::fromLocalFile(url.path()).toString();
}

QString attachmentLabel(const Attachment &attachment)
{
    switch (attachment.kind) {
    case Attachment::Kind::Document:
    case Attachment::Kind::InView:
    case Attachment::Kind::Image:
    case Attachment::Kind::Audio:
    case Attachment::Kind::Video:
        return attachment.name;
    case Attachment::Kind::Selection:
        return attachment.name + u":"_s + lines(attachment);
    case Attachment::Kind::Problems:
        return QObject::tr("Problems in %1").arg(attachment.name);
    }
    return {};
}

QJsonArray promptBlocks(
    const QString &text,
    const QList<Attachment> &attachments,
    bool embedded,
    const std::function<QString(const QUrl &)> &documentText
)
{
    QJsonArray blocks{textBlock(text)};
    for (const Attachment &attachment : attachments) {
        blocks.append(blockOf(attachment, embedded, documentText));
    }
    return blocks;
}

} // namespace kode::plugins::agents
