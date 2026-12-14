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
// A video as a link to its file (no ACP block takes video) and, where the agent takes images,
// frames spread over it, each an image named by its time: one for each kFrameSeconds, at most
// `frames` (the setting: kVideoFrames unless changed, up to kMaxVideoFrames; 0: none), each at
// most kFrameEdge pixels a side (about a quarter of a full image's tokens). `copied`: the file's
// bytes too, in the link's data, for a folder's host (at most kVideoCopyBytes).
inline constexpr qint32 kFrameSeconds{2};
inline constexpr qint32 kFrameEdge{768};
inline constexpr qint32 kVideoFrames{16};
inline constexpr qint32 kMaxVideoFrames{64};
inline constexpr qsizetype kVideoCopyBytes{500'000'000};
[[nodiscard]] QList<Attachment> videoAttachments(const QString &path, qint32 frames, bool copied);
// The file is an image, an audio file or a video, by its name.
[[nodiscard]] bool isMediaFile(const QString &path);
[[nodiscard]] bool isVideoFile(const QString &path);

} // namespace kode::plugins::agents
