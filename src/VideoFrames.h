#pragma once

#include <QImage>
#include <QList>
#include <QString>

namespace kode::plugins::agents
{

// A frame of a video and where it is, in seconds.
struct VideoFrame {
    QImage image;
    qreal seconds{0};
};

// A frame for each `every` seconds of the video at `path`, at most `count`, spread over it
// (AVFoundation), each at most `edge` pixels a side; none when it cannot be read. Slow: run on a
// worker.
[[nodiscard]] QList<VideoFrame> videoFrames(const QString &path, qint32 count, qreal every, qint32 edge);

} // namespace kode::plugins::agents
