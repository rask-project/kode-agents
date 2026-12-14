#include "VideoFrames.h"

#import <AVFoundation/AVFoundation.h>
#import <CoreGraphics/CoreGraphics.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace kode::plugins::agents
{
namespace
{

struct ColorSpaceRelease {
    void operator()(CGColorSpaceRef space) const { CGColorSpaceRelease(space); }
};
struct ContextRelease {
    void operator()(CGContextRef context) const { CGContextRelease(context); }
};

QImage imageOf(CGImageRef frame)
{
    const auto width{static_cast<qint32>(CGImageGetWidth(frame))};
    const auto height{static_cast<qint32>(CGImageGetHeight(frame))};
    QImage image{width, height, QImage::Format_ARGB32_Premultiplied};
    const std::unique_ptr<CGColorSpace, ColorSpaceRelease> space{CGColorSpaceCreateDeviceRGB()};
    const std::unique_ptr<CGContext, ContextRelease> context{CGBitmapContextCreate(
        image.bits(),
        static_cast<size_t>(width),
        static_cast<size_t>(height),
        8,
        static_cast<size_t>(image.bytesPerLine()),
        space.get(),
        kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Host
    )};
    if (context == nullptr) {
        return {};
    }
    CGContextDrawImage(context.get(), CGRectMake(0, 0, width, height), frame);
    return image;
}

// The asset's duration in seconds, loaded on this (worker) thread; 0: unreadable.
qreal durationOf(AVURLAsset *asset)
{
    const dispatch_semaphore_t loaded{dispatch_semaphore_create(0)};
    [asset loadValuesAsynchronouslyForKeys:@[ @"duration" ]
                         completionHandler:^{
                           dispatch_semaphore_signal(loaded);
                         }];
    dispatch_semaphore_wait(loaded, DISPATCH_TIME_FOREVER);
    if ([asset statusOfValueForKey:@"duration" error:nil] != AVKeyValueStatusLoaded) {
        return 0;
    }
    return CMTimeGetSeconds(asset.duration);
}

} // namespace

QList<VideoFrame> videoFrames(const QString &path, qint32 count, qreal every, qint32 edge)
{
    QList<VideoFrame> frames;
    @autoreleasepool {
        AVURLAsset *const asset{[AVURLAsset URLAssetWithURL:[NSURL fileURLWithPath:path.toNSString()] options:nil]};
        const qreal duration{durationOf(asset)};
        if (!(duration > 0)) {
            return frames;
        }
        AVAssetImageGenerator *const generator{[AVAssetImageGenerator assetImageGeneratorWithAsset:asset]};
        generator.appliesPreferredTrackTransform = YES;
        generator.maximumSize = CGSizeMake(edge, edge);
        generator.requestedTimeToleranceBefore = kCMTimeZero;
        generator.requestedTimeToleranceAfter = kCMTimeZero;
        const qint32 taken{std::clamp(static_cast<qint32>(std::ceil(duration / every)), 1, std::max(count, 1))};
        for (qint32 i{0}; i < taken; ++i) {
            // The middle of each of `taken` equal spans.
            const qreal seconds{duration * (i + 0.5) / taken};
            const dispatch_semaphore_t done{dispatch_semaphore_create(0)};
            __block QImage image;
            [generator generateCGImageAsynchronouslyForTime:CMTimeMakeWithSeconds(seconds, 600)
                                          completionHandler:^(CGImageRef frame, CMTime, NSError *) {
                                            if (frame != nullptr) {
                                                image = imageOf(frame);
                                            }
                                            dispatch_semaphore_signal(done);
                                          }];
            dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
            if (!image.isNull()) {
                frames.emplace_back(VideoFrame{.image = std::move(image), .seconds = seconds});
            }
        }
    }
    return frames;
}

} // namespace kode::plugins::agents
