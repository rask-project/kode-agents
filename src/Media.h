#pragma once

#include "PromptContext.h"

#include <QImage>
#include <QList>
#include <QString>

#include <expected>

namespace kode::plugins::agents
{

// Images and audio sent with a prompt (docs/AGENTS.md, stage A8). Slow: run on a worker.

// An image as an `image` block takes it: PNG, JPEG, GIF or WebP, at most kImageEdge pixels a
// side and kImageBytes; a larger one scaled down, re-encoded (PNG, else JPEG).
inline constexpr qint32 kImageEdge{1568};
inline constexpr qsizetype kImageBytes{3'750'000};
// An audio file, as it is.
inline constexpr qsizetype kAudioBytes{25'000'000};

[[nodiscard]] std::expected<Attachment, QString> imageAttachment(const QImage &image, const QString &name);
// A file of either kind (`images`, `audio`: what the agent takes); what is wrong, else.
[[nodiscard]] std::expected<Attachment, QString> mediaAttachment(const QString &path, bool images, bool audio);
// A video as frames spread over it (no ACP block takes video), each an image named by its time.
inline constexpr qint32 kVideoFrames{8};
[[nodiscard]] std::expected<QList<Attachment>, QString> videoAttachments(const QString &path, bool images);
// The file is an image, an audio file or a video, by its name.
[[nodiscard]] bool isMediaFile(const QString &path);
[[nodiscard]] bool isVideoFile(const QString &path);

} // namespace kode::plugins::agents
