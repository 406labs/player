#pragma once
#include <QStringList>

namespace SubtitleLanguage {
inline const QStringList &translationCodes() {
    static const auto codes = QStringLiteral(
        "ar bg ca zh hr cs da nl en fi fr de el he hi hu id it ja ko ms no fa pl pt ro ru sk es sv th tr uk vi").split(' ');
    return codes;
}

// OpenSubtitles distinguishes these regional variants. The local translator
// and the playback track matcher use the base language instead.
inline const QStringList &choices() {
    static const auto codes = [] {
        QStringList list;
        for (const auto &code : translationCodes()) {
            if (code == "pt") list << "pt-br" << "pt-pt";
            else if (code == "zh") list << "zh-cn" << "zh-tw";
            else list << code;
        }
        return list;
    }();
    return codes;
}

inline int index(const QString &code) {
    if (code == "zh") return choices().indexOf("zh-cn");
    if (code == "pt") return choices().indexOf("pt-pt");
    return choices().indexOf(code);
}
}
