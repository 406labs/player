#include "SoakHandles.h"
#include "SoakLimit.h"
#include <QtGlobal>
#include <vector>

int main() {
    using V = SoakLimit::Verdict;
    const auto check = [](const char *name, std::vector<int> counts, std::vector<V> expected) {
        SoakLimit limit;
        for (size_t i = 0; i < counts.size(); ++i) {
            const auto verdict = limit.add(counts[i]);
            if (verdict != expected[i]) qFatal("%s: reading %d gave %d", name, int(i) + 1, verdict);
            if (limit.undecided() != (verdict == V::Over || verdict == V::Leak)) qFatal("%s: reading %d may end the soak", name, int(i) + 1);
        }
    };
    const auto U = V::Under, O = V::Over, B = V::Back, L = V::Leak;
    check("start", {2000, 100, 100, 1000, 1000}, {U, U, U, U, U});
    check("limit", {1000, 1000, 1000, 1000, 1128, 1129}, {U, U, U, U, U, O});
    check("spike", {1257, 1258, 1258, 1258, 1238, 1569, 1569, 1240, 1240}, {U, U, U, U, U, O, O, B, U});
    check("latest return", {1000, 1000, 1000, 1000, 1300, 1300, 1300, 1300, 1300, 1000}, {U, U, U, U, O, O, O, O, O, B});
    check("two spikes", {1000, 1000, 1000, 1000, 1300, 1000, 1300, 1000}, {U, U, U, U, O, B, O, B});
    check("jump that stays", {1000, 1000, 1000, 1000, 1300, 1300, 1300, 1300, 1300, 1300}, {U, U, U, U, O, O, O, O, O, L});
    check("steady growth", {1000, 1000, 1000, 1000, 1060, 1120, 1180, 1240, 1300, 1360, 1420, 1480}, {U, U, U, U, U, U, O, O, O, O, O, L});
    // It fell, but not under the limit.
    check("partial return", {1000, 1000, 1000, 1000, 1500, 1200, 1200, 1200, 1200, 1200}, {U, U, U, U, O, O, O, O, O, L});

    const auto grows = [](std::vector<int> counts) {
        SoakLimit limit;
        bool grows = false;
        for (int count : counts) grows |= limit.growsSteadily(count);
        return grows;
    };
    if (grows({320, 320, 640, 640, 960, 960, 1280, 1280, 1600, 1600})) qFatal("jumps in the file type keys");
    if (grows({320, 321, 322, 323, 324, 325, 326, 327, 327, 328})) qFatal("growth that stops");
    if (!grows({320, 321, 322, 323, 324, 325, 326, 327, 328})) qFatal("steady growth in the file type keys");

    for (const auto *path : {R"(\REGISTRY\MACHINE\SOFTWARE\Classes\pngfile)", R"(\REGISTRY\MACHINE\SOFTWARE\Classes)", R"(\REGISTRY\USER\S-1-5-21-1_Classes\AppX1)",
                             R"(\REGISTRY\USER\S-1-5-21-1\Software\CLASSES\.mkv\OpenWithProgids)"})
        if (!SoakHandles::isFileType(path)) qFatal("%s is a file type", path);
    for (const auto *path : {R"(\REGISTRY\MACHINE\SOFTWARE\RegisteredApplications)", R"(\REGISTRY\USER\S-1-5-21-1\Software\406labs\Player)", R"(\REGISTRY\MACHINE\SOFTWARE\ClassesOther\a)"})
        if (SoakHandles::isFileType(path)) qFatal("%s isn't a file type", path);
}
