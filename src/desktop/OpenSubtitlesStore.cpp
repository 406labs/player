#include "OpenSubtitlesStore.h"
#include "Profile.h"

namespace {
enum class Found { Yes, No, Failed };
}

#if defined(Q_OS_MACOS)
#include <Security/Security.h>

namespace {
CFMutableDictionaryRef keychainQuery(CFStringRef service, CFStringRef account = CFSTR("OpenSubtitles")) {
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

// Each edition keeps its own item. Swift Player's item has the same service as the release
// build's but the account "credentials", so the two never meet.
CFStringRef service(const QString &credential) { return (credential + ".opensubtitles").toCFString(); }

Found read(const QString &credential, QByteArray &data) {
    const auto name = service(credential);
    const OSStatus status = readItem(keychainQuery(name), data);
    CFRelease(name);
    return status == errSecSuccess ? Found::Yes : status == errSecItemNotFound ? Found::No : Found::Failed;
}

bool write(const QString &credential, const QByteArray &data) {
    const auto name = service(credential);
    auto query = keychainQuery(name);
    CFRelease(name);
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
}

bool SubtitleStore::loadPlayer(QByteArray &data) {
    data.clear();
    for (auto service : {CFSTR("com.406labs.player.opensubtitles"), CFSTR("com.carlos.player.opensubtitles")}) {
        const auto status = readItem(keychainQuery(service, CFSTR("credentials")), data);
        if (status != errSecItemNotFound) return status == errSecSuccess && !data.isEmpty();
    }
    return true;
}

#elif defined(Q_OS_WIN)
#include <qt_windows.h>
#include <wincred.h>
#include <string>

namespace {
std::wstring target(const QString &credential) { return (credential + ".opensubtitles").toStdWString(); }

Found read(const QString &credential, QByteArray &data) {
    PCREDENTIALW record = nullptr;
    const auto name = target(credential);
    if (!CredReadW(name.c_str(), CRED_TYPE_GENERIC, 0, &record)) return GetLastError() == ERROR_NOT_FOUND ? Found::No : Found::Failed;
    data = QByteArray(reinterpret_cast<const char *>(record->CredentialBlob), record->CredentialBlobSize);
    CredFree(record);
    return Found::Yes;
}

bool write(const QString &credential, const QByteArray &data) {
    auto name = target(credential);
    if (data.isEmpty())
        return CredDeleteW(name.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
    if (data.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE) return false;
    CREDENTIALW record{};
    record.Type = CRED_TYPE_GENERIC;
    record.TargetName = name.data();
    record.CredentialBlobSize = DWORD(data.size());
    record.CredentialBlob = reinterpret_cast<BYTE *>(const_cast<char *>(data.constData()));
    record.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&record, 0);
}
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

namespace {
bool secretTool(const QString &credential, QStringList args, QByteArray *result, const QByteArray &input = {}) {
    // libsecret-tools accepts the secret on stdin, never in the process list.
    args << "application" << credential << "service" << "opensubtitles";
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

// secret-tool reports a missing secret and a locked store the same way.
Found read(const QString &credential, QByteArray &data) {
    if (!SubtitleStore::secretToolAvailable()) return Found::Failed;
    return secretTool(credential, {"lookup"}, &data) && !data.isEmpty() ? Found::Yes : Found::No;
}

bool write(const QString &credential, const QByteArray &data) {
    if (data.isEmpty()) return secretTool(credential, {"clear"}, nullptr);
    const auto label = Profile::isDev() ? QStringLiteral("Player Dev OpenSubtitles") : QStringLiteral("Player OpenSubtitles");
    return secretTool(credential, {"store", "--label=" + label}, nullptr, data);
}
}
#endif

// A missing credential falls back to the previous profile's: Player moves it into its own
// item, and Player Dev copies the release build's.
bool SubtitleStore::load(QByteArray &data) {
    switch (read(Profile::credential(), data)) {
    case Found::Yes: return true;
    case Found::Failed: return false;
    case Found::No: break;
    }
    for (const auto &fallback : Profile::credentialFallbacks()) {
        switch (read(fallback, data)) {
        case Found::Failed: return false;
        case Found::No: continue;
        case Found::Yes:
            if (write(Profile::credential(), data) && Profile::movesCredentials()) write(fallback, {});
            return true;
        }
    }
    return false;
}

// Player also clears the legacy credential, which a move may have left behind when it couldn't
// remove it, so a forgotten password or a removed key never survives there.
bool SubtitleStore::save(const QByteArray &data) {
    const bool saved = write(Profile::credential(), data);
    if (saved && Profile::movesCredentials())
        for (const auto &fallback : Profile::credentialFallbacks()) write(fallback, {});
    return saved;
}
