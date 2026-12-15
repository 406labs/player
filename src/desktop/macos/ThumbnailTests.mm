#import "Thumbnail.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

int main(int argc, char **argv) {
    @autoreleasepool {
        QCoreApplication app(argc, argv);
        QTemporaryDir dir;
        CHECK(dir.isValid() && QDir::setCurrent(dir.path()));
        auto encode = [](QStringList args) {
            return QProcess::execute("ffmpeg", QStringList{"-nostdin", "-loglevel", "error"} + args) == 0;
        };
        auto checkImage = [](NSString *file, size_t width, size_t height, int channel) {
            CGImageRef image = copyThumbnail([NSURL fileURLWithPath:file], 240);
            if (!image) return false;
            CFDataRef bytes = CGDataProviderCopyData(CGImageGetDataProvider(image));
            bool valid = CGImageGetWidth(image) == width && CGImageGetHeight(image) == height
                && bytes && CFDataGetBytePtr(bytes)[channel] > 220;
            if (bytes) CFRelease(bytes);
            CGImageRelease(image);
            return valid;
        };
        CHECK(encode({"-f", "lavfi", "-i", "color=red:size=400x300:duration=2", "-vf", "setsar=4/3",
                      "-c:v", "mpeg4", "wide.mkv"}));
        CHECK(checkImage(@"wide.mkv", 240, 135, 0));
        CGImageRef frame = copyThumbnail([NSURL fileURLWithPath:@"wide.mkv"], 240);
        CHECK(frame);
        CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
        for (CGFloat scale : {1.0, 2.0}) {
            CGContextRef context = CGBitmapContextCreate(nullptr, 128, 72, 8, 128 * 4, rgb,
                                                         kCGImageAlphaPremultipliedLast);
            CHECK(context);
            CGContextScaleCTM(context, scale, scale);
            drawThumbnail(context, frame);
            auto *pixels = static_cast<unsigned char *>(CGBitmapContextGetData(context));
            for (int corner : {0, 127, 71 * 128, 72 * 128 - 1})
                CHECK(pixels[corner * 4] > 220 && pixels[corner * 4 + 3] == 255);
            CGContextRelease(context);
        }
        CGColorSpaceRelease(rgb);
        CGImageRelease(frame);
        CHECK(encode({"-f", "lavfi", "-i", "color=blue:size=320x480:duration=0.2", "-c:v", "mpeg4", "short clip.avi"}));
        CHECK(checkImage(@"short clip.avi", 160, 240, 2));
        CHECK(encode({"-f", "lavfi", "-i", "sine=duration=1", "plain.flac"}));
        CHECK(encode({"-i", "plain.flac", "-f", "lavfi", "-i", "color=lime:size=300x300:duration=0.01",
                      "-map", "0:a", "-map", "1:v", "-c:a", "copy", "-c:v", "png", "-disposition:v", "attached_pic", "album.flac"}));
        CHECK(checkImage(@"album.flac", 240, 240, 1));
        CHECK(!copyThumbnail([NSURL fileURLWithPath:@"plain.flac"], 240));
        QFile broken("broken.mkv");
        CHECK(broken.open(QIODevice::WriteOnly) && broken.write("broken") == 6);
        broken.close();
        CHECK(!copyThumbnail([NSURL fileURLWithPath:@"broken.mkv"], 240));
    }
}
