#include "Media.h"

#include "VideoFrames.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QMimeDatabase>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

constexpr qint32 kThumbnailEdge{160};
constexpr qint32 kJpegQuality{85};

QString tr(const char *text)
{
    return QCoreApplication::translate("Media", text);
}

QByteArray encoded(const QImage &image, const char *format, qint32 quality = -1)
{
    QByteArray bytes;
    QBuffer buffer{&bytes};
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, format, quality);
    return bytes;
}

QString thumbnailOf(const QImage &image)
{
    const QImage small{
        image.width() > kThumbnailEdge || image.height() > kThumbnailEdge
            ? image.scaled(kThumbnailEdge, kThumbnailEdge, Qt::KeepAspectRatio, Qt::SmoothTransformation)
            : image
    };
    return u"data:image/png;base64,"_s + QString::fromLatin1(encoded(small, "PNG").toBase64());
}

bool takenAsItIs(const QString &mimeType)
{
    return mimeType == u"image/png"_s || mimeType == u"image/jpeg"_s || mimeType == u"image/gif"_s ||
           mimeType == u"image/webp"_s;
}

} // namespace

std::expected<Attachment, QString> imageAttachment(const QImage &image, const QString &name)
{
    if (image.isNull()) {
        return std::unexpected{tr("%1 is not an image Kode can read.").arg(name)};
    }
    const QImage fitted{
        image.width() > kImageEdge || image.height() > kImageEdge
            ? image.scaled(kImageEdge, kImageEdge, Qt::KeepAspectRatio, Qt::SmoothTransformation)
            : image
    };
    QByteArray bytes{encoded(fitted, "PNG")};
    QString mimeType{u"image/png"_s};
    if (bytes.size() > kImageBytes) {
        bytes = encoded(fitted.convertToFormat(QImage::Format_RGB32), "JPEG", kJpegQuality);
        mimeType = u"image/jpeg"_s;
    }
    Attachment attachment;
    attachment.name = name;
    attachment.kind = Attachment::Kind::Image;
    attachment.mimeType = mimeType;
    attachment.data = bytes.toBase64();
    attachment.thumbnail = thumbnailOf(fitted);
    return attachment;
}

bool isMediaFile(const QString &path)
{
    const QString mimeType{QMimeDatabase{}.mimeTypeForFile(path).name()};
    return mimeType.startsWith(u"image/"_s) || mimeType.startsWith(u"audio/"_s) || mimeType.startsWith(u"video/"_s);
}

bool isVideoFile(const QString &path)
{
    return QMimeDatabase{}.mimeTypeForFile(path).name().startsWith(u"video/"_s);
}

std::expected<QList<Attachment>, QString> videoAttachments(const QString &path, bool images)
{
    const QString name{QFileInfo{path}.fileName()};
    if (!images) {
        return std::unexpected{tr("The agent does not take images, which a video is sent as.")};
    }
    const QList<VideoFrame> frames{videoFrames(path, kVideoFrames, kImageEdge)};
    if (frames.isEmpty()) {
        return std::unexpected{tr("%1 is not a video Kode can read.").arg(name)};
    }
    QList<Attachment> attachments;
    for (const VideoFrame &frame : frames) {
        const auto seconds{static_cast<qint32>(frame.seconds)};
        const QString at{u"%1:%2"_s.arg(seconds / 60).arg(seconds % 60, 2, 10, QChar{u'0'})};
        if (auto attachment{imageAttachment(frame.image, u"%1 %2"_s.arg(name, at))}; attachment) {
            attachments.emplace_back(*std::move(attachment));
        }
    }
    return attachments;
}

std::expected<Attachment, QString> mediaAttachment(const QString &path, bool images, bool audio)
{
    const QString name{QFileInfo{path}.fileName()};
    const QString mimeType{QMimeDatabase{}.mimeTypeForFile(path).name()};
    if (mimeType.startsWith(u"audio/"_s)) {
        if (!audio) {
            return std::unexpected{tr("The agent does not take audio.")};
        }
        if (QFileInfo{path}.size() > kAudioBytes) {
            return std::unexpected{tr("%1 is too large to send.").arg(name)};
        }
        QFile file{path};
        if (!file.open(QIODevice::ReadOnly)) {
            return std::unexpected{file.errorString()};
        }
        Attachment attachment;
        attachment.name = name;
        attachment.kind = Attachment::Kind::Audio;
        attachment.mimeType = mimeType;
        attachment.data = file.readAll().toBase64();
        return attachment;
    }
    if (!mimeType.startsWith(u"image/"_s)) {
        return std::unexpected{tr("%1 is not an image, an audio file or a video.").arg(name)};
    }
    if (!images) {
        return std::unexpected{tr("The agent does not take images.")};
    }
    QImageReader reader{path};
    reader.setAutoTransform(true);
    const QSize size{reader.size()};
    const bool fits{size.width() <= kImageEdge && size.height() <= kImageEdge};
    const QImage image{reader.read()};
    if (image.isNull()) {
        return std::unexpected{tr("%1 is not an image Kode can read.").arg(name)};
    }
    // Sent as it is where it can be: no quality lost.
    if (QFile file{path};
        takenAsItIs(mimeType) && fits && file.size() <= kImageBytes && file.open(QIODevice::ReadOnly)) {
        Attachment attachment;
        attachment.name = name;
        attachment.kind = Attachment::Kind::Image;
        attachment.mimeType = mimeType;
        attachment.data = file.readAll().toBase64();
        attachment.thumbnail = thumbnailOf(image);
        return attachment;
    }
    return imageAttachment(image, name);
}

} // namespace kode::plugins::agents
