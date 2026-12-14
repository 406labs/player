#pragma once
#include <QFile>
#include <QVariantMap>
#include <QXmlStreamReader>

// Foundation writes ~/.config/Player.plist as XML. Qt's native Linux
// settings reader expects INI. Read only the sections the importer supports.
namespace LinuxPreferences {
inline bool dictionary(QXmlStreamReader &xml, QVariantMap &values, bool root) {
    if (xml.name() != u"dict") return false;
    while (xml.readNextStartElement()) {
        if (xml.name() != u"key") return false;
        const auto key = xml.readElementText();
        if (values.contains(key) || !xml.readNextStartElement()) return false;
        if (root && (key == "appearancePreferences" || key == "playbackPreferences")) {
            QVariantMap section;
            if (!dictionary(xml, section, false)) return false;
            values.insert(key, section);
        } else if (root && (key == "themes" || key == "trackPreferences" || key == "controllerLayout")) {
            if (xml.name() != u"data") return false;
            auto data = xml.readElementText();
            data.remove(QChar(' ')).remove(QChar('\n')).remove(QChar('\r')).remove(QChar('\t'));
            values.insert(key, QByteArray::fromBase64(data.toLatin1(), QByteArray::AbortOnBase64DecodingErrors));
        } else if (root) {
            xml.skipCurrentElement();
        } else if (xml.name() == u"true" || xml.name() == u"false") {
            values.insert(key, xml.name() == u"true");
            xml.skipCurrentElement();
        } else if (xml.name() == u"integer" || xml.name() == u"real") {
            bool valid = false;
            const auto number = xml.readElementText().toDouble(&valid);
            if (!valid || !qIsFinite(number)) return false;
            values.insert(key, number);
        } else if (xml.name() == u"string") {
            values.insert(key, xml.readElementText());
        } else {
            xml.skipCurrentElement();
        }
    }
    return !xml.hasError();
}

inline bool read(const QString &path, QVariantMap &values) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 8 * 1024 * 1024) return false;
    QXmlStreamReader xml(&file);
    if (!xml.readNextStartElement() || xml.name() != u"plist" || !xml.readNextStartElement()
        || !dictionary(xml, values, true) || xml.readNextStartElement()) return false;
    while (!xml.atEnd()) xml.readNext();
    return !xml.hasError();
}
}
