#include "OpenSubtitlesStore.h"

#if defined(Q_OS_MACOS)
#include <Security/Security.h>

namespace {
CFMutableDictionaryRef keychainQuery(CFStringRef service = CFSTR("com.406labs.player.qt-prototype.opensubtitles"),
                                     CFStringRef account = CFSTR("OpenSubtitles")) {
    auto query = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                           &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query, kSecAttrService, service);
    CFDictionarySetValue(query, kSecAttrAccount, account);
    return query;
}

OSStatus readItem(CFMutableDictionaryRef query, QByteArray &data) {
    CFDictionarySetValue(query, kSecReturnData, kCFBooleanTrue);
    CFTypeRef result = nullptr;
    const OSStatus status = SecItemCopyMatching(query, &result);
    CFRelease(query);
    if (status != errSecSuccess) return status;
    data = QByteArray::fromCFData(static_cast<CFDataRef>(result));
    CFRelease(result);
    return errSecSuccess;
}
}

bool SubtitleStore::load(QByteArray &data) {
    return readItem(keychainQuery(), data) == errSecSuccess;
}

bool SubtitleStore::loadPlayer(QByteArray &data) {
    data.clear();
    for (auto service : {CFSTR("com.406labs.player.opensubtitles"), CFSTR("com.carlos.player.opensubtitles")}) {
        const auto status = readItem(keychainQuery(service, CFSTR("credentials")), data);
        if (status != errSecItemNotFound) return status == errSecSuccess && !data.isEmpty();
    }
    return true;
}

bool SubtitleStore::save(const QByteArray &data) {
    auto query = keychainQuery();
    if (data.isEmpty()) {
        const OSStatus status = SecItemDelete(query);
        CFRelease(query);
        return status == errSecSuccess || status == errSecItemNotFound;
    }
    CFDataRef value = data.toCFData();
    auto attributes = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                 &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(attributes, kSecValueData, value);
    OSStatus status = SecItemUpdate(query, attributes);
    if (status == errSecItemNotFound) {
        CFDictionarySetValue(query, kSecValueData, value);
        status = SecItemAdd(query, nullptr);
    }
    CFRelease(attributes);
    CFRelease(query);
    CFRelease(value);
    return status == errSecSuccess;
}

#elif defined(Q_OS_WIN)
#include <qt_windows.h>
#include <wincred.h>

static wchar_t target[] = L"com.406labs.player.qt-prototype.opensubtitles";

bool SubtitleStore::load(QByteArray &data) {
    PCREDENTIALW record = nullptr;
    if (!CredReadW(target, CRED_TYPE_GENERIC, 0, &record)) return false;
    data = QByteArray(reinterpret_cast<const char *>(record->CredentialBlob), record->CredentialBlobSize);
    CredFree(record);
    return true;
}

bool SubtitleStore::save(const QByteArray &data) {
    if (data.isEmpty())
        return CredDeleteW(target, CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
    if (data.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE) return false;
    CREDENTIALW record{};
    record.Type = CRED_TYPE_GENERIC;
    record.TargetName = target;
    record.CredentialBlobSize = DWORD(data.size());
    record.CredentialBlob = reinterpret_cast<BYTE *>(const_cast<char *>(data.constData()));
    record.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&record, 0);
}

#else
#include <QCoreApplication>
#include <QFileInfo>
#include <QProcess>

// The AppImage carries its own copy beside Player. Other builds use the system's.
static QString secretToolPath() {
    const auto bundled = QCoreApplication::applicationDirPath() + "/secret-tool";
    return QFileInfo(bundled).isExecutable() ? bundled : QStringLiteral("/usr/bin/secret-tool");
}

bool SubtitleStore::secretToolAvailable() {
    const QFileInfo tool(secretToolPath());
    return tool.isFile() && tool.isExecutable();
}

static bool secretTool(QStringList args, QByteArray *result, const QByteArray &input = {}) {
    // libsecret-tools accepts the secret on stdin, never in the process list.
    args << "application" << "com.406labs.player.qt-prototype" << "service" << "opensubtitles";
    QProcess process;
    process.start(secretToolPath(), args);
    if (!process.waitForStarted(3000)) return false;
    if (!input.isEmpty()) process.write(input);
    process.closeWriteChannel();
    if (!process.waitForFinished(15000) || process.exitStatus() != QProcess::NormalExit ||
        process.exitCode() != 0) return false;
    if (result) *result = process.readAllStandardOutput().trimmed();
    return true;
}

bool SubtitleStore::load(QByteArray &data) {
    return secretTool({"lookup"}, &data);
}

bool SubtitleStore::save(const QByteArray &data) {
    if (data.isEmpty()) return secretTool({"clear"}, nullptr);
    return secretTool({"store", "--label=Player Qt OpenSubtitles"}, nullptr, data);
}
#endif
