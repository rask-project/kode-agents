#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QList>
#include <QString>
#include <QUrl>

#include <functional>

namespace kode::plugins::agents
{

// Something of the editor's sent along with a prompt, read when attached.
struct Attachment {
    // InView: the document in view, always a link (the agent reads it if it needs it). Image,
    // Audio: a file or a pasted image, its bytes in the prompt (A8). Video: a link to the file, as
    // a terminal agent is given it (no ACP block takes video), its frames as images beside it.
    enum class Kind : quint8 {
        Document,
        Selection,
        Problems,
        InView,
        Image,
        Audio,
        Video
    };

    QUrl url;
    QString name;
    // A selection's text, the problems' lines; a document's is read when sent.
    QString text;
    // An image's or an audio file's: its MIME type, its bytes in base64; an image's thumbnail
    // (a data: URL) for the composer and the transcript.
    QString mimeType;
    QString thumbnail;
    QByteArray data;
    // A selection's lines, 1-based.
    qint64 firstLine{0};
    qint64 lastLine{0};
    // A video and its frames (images): the video's file name, and their group (one per video
    // attached); a group is one chip in the composer.
    QString video;
    QString group;
    Kind kind{Kind::Document};
};

// The agent's URI for a file: on a host, its path there.
[[nodiscard]] QString agentUri(const QUrl &url);
// How the composer and the transcript name it: "Main.qml", "Main.qml:12–20", "Problems in Main.qml".
[[nodiscard]] QString attachmentLabel(const Attachment &attachment);
// The prompt's blocks: its text, then each attachment — a resource where the agent
// takes embedded context (`embedded`), else a link or text. `documentText` gives a
// document's text when sent.
[[nodiscard]] QJsonArray promptBlocks(
    const QString &text,
    const QList<Attachment> &attachments,
    bool embedded,
    const std::function<QString(const QUrl &)> &documentText
);

} // namespace kode::plugins::agents
