#include "../AppIconChecks.h"
#include <QCoreApplication>
#include <QDebug>
#include <QProcess>
#include <QTemporaryDir>
#import <AppKit/AppKit.h>

// Read through Finder's icon service in a fresh process after each writer exits.
static bool matches(NSString *path, QColor background, QColor accent) {
    NSImage *image = [NSWorkspace.sharedWorkspace iconForFile:path];
    image.size = NSMakeSize(128, 128);
    NSBitmapImageRep *bitmap = [NSBitmapImageRep imageRepWithData:image.TIFFRepresentation];
    if (!bitmap) return false;
    auto sample = [&](double x) {
        NSColor *color = [[bitmap colorAtX:NSInteger(bitmap.pixelsWide * x) y:bitmap.pixelsHigh / 2]
            colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
        return QColor::fromRgbF(color.redComponent, color.greenComponent, color.blueComponent, color.alphaComponent);
    };
    const auto tile = sample(.25), play = sample(.5);
    // Icon Services applies lighting and color conversion to the displayed icon.
    auto close = [](QColor a, QColor b) {
        return a.alpha() > 240 && qAbs(a.red() - b.red()) < 50 &&
            qAbs(a.green() - b.green()) < 50 && qAbs(a.blue() - b.blue()) < 50;
    };
    if (close(tile, background) && close(play, accent)) return true;
    qWarning() << "Unexpected Finder icon colors" << tile << play;
    return false;
}

// One image of an ICNS file, by its size in pixels.
static QImage slot(NSString *path, int pixels) {
    NSImage *image = [[NSImage alloc] initWithContentsOfFile:path];
    for (NSImageRep *rep in image.representations) {
        if (![rep isKindOfClass:NSBitmapImageRep.class] || rep.pixelsWide != pixels) continue;
        NSData *png = [(NSBitmapImageRep *)rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        return QImage::fromData(QByteArray::fromNSData(png), "PNG").convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
    return {};
}

static bool same(const QImage &image, const QImage &expected) {
    if (image.isNull() || image.size() != expected.size()) return false;
    for (int y = 0; y < image.height(); ++y) for (int x = 0; x < image.width(); ++x)
        if (!AppIconChecks::alike(image.pixel(x, y), expected.pixel(x, y), 3)) return false;
    return true;
}

// The bundle this build produces: named and marked as a development build, showing the
// badged icon and still carrying the clean one that Player.app ships. It has no Quick Look
// extension, which macOS would list in System Settings once the build runs.
static bool devBundle(NSString *path) {
    NSDictionary *info = [NSDictionary dictionaryWithContentsOfFile:[path stringByAppendingPathComponent:@"Contents/Info.plist"]];
    if (![info[@"PlayerDevBuild"] isEqual:@YES] || ![info[@"CFBundleName"] isEqual:@"Player Dev"]
            || ![info[@"CFBundleExecutable"] isEqual:@"Player Dev"] || ![info[@"CFBundleIconFile"] isEqual:@"PlayerDev.icns"]
            || ![info[@"LSMinimumSystemVersion"] length]) {
        qWarning() << "Unexpected development bundle identity";
        return false;
    }
    if ([NSFileManager.defaultManager fileExistsAtPath:[path stringByAppendingPathComponent:@"Contents/PlugIns/PlayerThumbnails.appex"]]) {
        qWarning() << "The development bundle contains the Quick Look extension";
        return false;
    }
    NSString *resources = [path stringByAppendingPathComponent:@"Contents/Resources"];
    // Finder's smallest images and the largest, as iconutil stored them.
    for (int pixels : {16, 32, 1024}) {
        const auto clean = slot([resources stringByAppendingPathComponent:@"Player.icns"], pixels);
        const auto dev = slot([resources stringByAppendingPathComponent:@"PlayerDev.icns"], pixels);
        const auto expected = AppIcon::render(Qt::black, Qt::white, pixels);
        if (!same(clean, expected) || !same(dev, AppIcon::devBadge(expected, Qt::black, Qt::white))
                || !AppIconChecks::badged(clean, dev, Qt::black, Qt::white, 3)) {
            qWarning() << "Unexpected bundle icons at" << pixels;
            return false;
        }
    }
    return true;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        QCoreApplication app(argc, argv);
        const auto args = app.arguments();
        if (args.size() == 4) {
            const QColor background(args[2]), accent(args[3]);
            if (args[1] == "dev") return AppIcon::devBuild() ? 0 : 1;
            if (args[1] == "read")
                return matches(NSBundle.mainBundle.bundlePath, background, accent) ? 0 : 1;
            AppIcon::persist(args[1] == "reset" ? QImage() : AppIcon::render(background, accent));
            return 0;
        }
        if (!AppIconChecks::badges()) return 6;
        if (args.size() == 2 && !devBundle(args[1].toNSString())) return 7;
        // Only change Finder metadata on a disposable copy of the test bundle.
        QTemporaryDir dir;
        const auto bundle = dir.filePath("Test.app");
        if (!dir.isValid() || QProcess::execute("/usr/bin/ditto",
                {QString::fromNSString(NSBundle.mainBundle.bundlePath), bundle}) != 0) return 1;
        auto run = [&](QString action, QString tile, QString play) {
            return QProcess::execute(bundle + "/Contents/MacOS/finder-icon-tests", {action, tile, play}) == 0;
        };
        if (!run("read", "black", "white")) return 2;
        if (!run("write", "#0f0f11", "red") || !run("read", "#0f0f11", "red")) return 3;
        if (!run("write", "white", "black") || !run("read", "white", "black")) return 4;
        if (!run("reset", "black", "white") || !run("read", "black", "white")) return 5;
        // Only the marker in Info.plist makes a bundle a development build.
        if (run("dev", "black", "white")) return 8;
        if (QProcess::execute("/usr/bin/plutil", {"-insert", "PlayerDevBuild", "-bool", "true", bundle + "/Contents/Info.plist"}) != 0
            || !run("dev", "black", "white")) return 9;
        return 0;
    }
}
