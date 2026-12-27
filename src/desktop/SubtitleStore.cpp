#include "SubtitleStore.h"
#include "Profile.h"

#if defined(Q_OS_MACOS)
#include <Security/Security.h>

namespace SubtitleStore {
// Each edition keeps its own items. The original Swift Player's item has the same service as
// the release build's for OpenSubtitles, but the account "credentials", so it's never touched.
static CFMutableDictionaryRef keychainQuery(const QString &credential, Service service) {
    const bool subdl = service == Service::SubDL;
    auto query = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                           &kCFTypeDictionaryValueCallBacks);
    const auto name = (credential + (subdl ? ".subdl" : ".opensubtitles")).toCFString();
    CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query, kSecAttrService, name);
    CFDictionarySetValue(query, kSecAttrAccount, subdl ? CFSTR("SubDL") : CFSTR("OpenSubtitles"));
    CFRelease(name);
    return query;
}

Found read(const QString &credential, Service service, QByteArray &data) {
    auto query = keychainQuery(credential, service);
    CFDictionarySetValue(query, kSecReturnData, kCFBooleanTrue);
    CFTypeRef result = nullptr;
    const OSStatus status = SecItemCopyMatching(query, &result);
    CFRelease(query);
    if (status != errSecSuccess) return status == errSecItemNotFound ? Found::No : Found::Failed;
    data = QByteArray::fromCFData(static_cast<CFDataRef>(result));
    CFRelease(result);
    return Found::Yes;
}

bool write(const QString &credential, Service service, const QByteArray &data) {
    auto query = keychainQuery(credential, service);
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

bool forget(const QString &credential, Service service) {
    // Changing a locked keychain would ask for its password.
    SecKeychainStatus state = 0;
QT_WARNING_PUSH
QT_WARNING_DISABLE_DEPRECATED
    const bool unlocked = SecKeychainGetStatus(nullptr, &state) == errSecSuccess && (state & kSecUnlockStateStatus);
QT_WARNING_POP
    return unlocked && write(credential, service, {});
}
}

#elif defined(Q_OS_WIN)
#include <qt_windows.h>
#include <wincred.h>
#include <string>

namespace SubtitleStore {
static std::wstring target(const QString &credential, Service service) {
    return (credential + (service == Service::SubDL ? ".subdl" : ".opensubtitles")).toStdWString();
}

Found read(const QString &credential, Service service, QByteArray &data) {
    PCREDENTIALW record = nullptr;
    const auto name = target(credential, service);
    if (!CredReadW(name.c_str(), CRED_TYPE_GENERIC, 0, &record)) return GetLastError() == ERROR_NOT_FOUND ? Found::No : Found::Failed;
    data = QByteArray(reinterpret_cast<const char *>(record->CredentialBlob), record->CredentialBlobSize);
    CredFree(record);
    return Found::Yes;
}

bool write(const QString &credential, Service service, const QByteArray &data) {
    auto name = target(credential, service);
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

bool forget(const QString &credential, Service service) { return write(credential, service, {}); }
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

namespace SubtitleStore {
bool secretToolAvailable() {
    const QFileInfo tool(secretToolPath());
    return tool.isFile() && tool.isExecutable();
}

static bool secretTool(const QString &credential, Service service, QStringList args, QByteArray *result, const QByteArray &input = {}) {
    // libsecret-tools accepts the secret on stdin, never in the process list.
    args << "application" << credential << "service" << (service == Service::SubDL ? "subdl" : "opensubtitles");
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
Found read(const QString &credential, Service service, QByteArray &data) {
    if (!secretToolAvailable()) return Found::Failed;
    return secretTool(credential, service, {"lookup"}, &data) && !data.isEmpty() ? Found::Yes : Found::No;
}

// Finds a credential without ever asking to unlock the store. Failed includes a locked one.
static Found search(const QString &credential, Service service) {
    QByteArray items;
    if (!secretToolAvailable() || !secretTool(credential, service, {"search", "--all"}, &items)) return Found::Failed;
    if (items.isEmpty()) return Found::No;
    // A locked item is listed without its secret.
    return items.contains("\nsecret = ") ? Found::Yes : Found::Failed;
}

bool write(const QString &credential, Service service, const QByteArray &data) {
    // secret-tool also fails when there's nothing to clear.
    if (data.isEmpty()) return secretTool(credential, service, {"clear"}, nullptr) || search(credential, service) == Found::No;
    const auto label = QStringLiteral("--label=%1 %2").arg(Profile::isDev() ? "Player Dev" : "Player",
                                                            service == Service::SubDL ? "SubDL" : "OpenSubtitles");
    return secretTool(credential, service, {"store", label}, nullptr, data);
}

bool forget(const QString &credential, Service service) {
    const auto found = search(credential, service);
    return found == Found::No || (found == Found::Yes && write(credential, service, {}));
}
}
#endif

namespace SubtitleStore {
// Player Dev starts with the release build's key until it has its own.
bool load(QByteArray &key) {
    const auto own = read(Profile::credential(), Service::SubDL, key);
    if (own != Found::No || !Profile::isDev()) return own == Found::Yes;
    if (read(Profile::release().credential, Service::SubDL, key) != Found::Yes) return false;
    write(Profile::credential(), Service::SubDL, key);
    return true;
}

bool save(const QByteArray &key) { return write(Profile::credential(), Service::SubDL, key); }

// Player also clears the profile it replaced. Player Dev leaves the release build's alone.
bool forgetOpenSubtitles() {
    bool forgotten = forget(Profile::credential(), Service::OpenSubtitles);
    if (Profile::movesCredentials())
        for (const auto &earlier : Profile::credentialFallbacks()) forgotten = forget(earlier, Service::OpenSubtitles) && forgotten;
    return forgotten;
}
}
