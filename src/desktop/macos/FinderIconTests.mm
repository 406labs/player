#include "../AppIcon.h"
#include <QCoreApplication>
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

int main(int argc, char **argv) {
    @autoreleasepool {
        QCoreApplication app(argc, argv);
        const auto args = app.arguments();
        if (args.size() == 4) {
            const QColor background(args[2]), accent(args[3]);
            if (args[1] == "read")
                return matches(NSBundle.mainBundle.bundlePath, background, accent) ? 0 : 1;
            AppIcon::persist(args[1] == "reset" ? QImage() : AppIcon::render(background, accent));
            return 0;
        }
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
        return 0;
    }
}
