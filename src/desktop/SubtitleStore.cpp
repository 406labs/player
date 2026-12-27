#include "SubtitleStore.h"
#include "Profile.h"
#include <QSettings>

#if !defined(Q_OS_WIN)
// What the user sees in the system's own list of saved passwords.
static QString label(SubtitleStore::Service service) {
    return QStringLiteral("%1 %2").arg(Profile::isDev() ? "Player Dev" : "Player",
                                       service == SubtitleStore::Service::SubDL ? "SubDL" : "OpenSubtitles");
}
#endif

#if defined(Q_OS_MACOS)
#include <QMutex>
#include <Security/Security.h>

namespace SubtitleStore {
QT_WARNING_PUSH
QT_WARNING_DISABLE_DEPRECATED
// Null for the user's own keychains.
static SecKeychainRef keychain = nullptr;
void useKeychain(SecKeychainRef other) { keychain = other; }

// Quiet turns prompts off for the whole process, so nothing else may use the keychain meanwhile.
static QMutex access;

// While one exists, macOS returns an error where it would ask for a password or permission.
class Quiet {
    const QMutexLocker<QMutex> lock{&access};
    Boolean before = true;
public:
    Quiet() {
        SecKeychainGetUserInteractionAllowed(&before);
        SecKeychainSetUserInteractionAllowed(false);
    }
    ~Quiet() { SecKeychainSetUserInteractionAllowed(before); }
};

static bool unlocked() {
    SecKeychainStatus state = 0;
    return SecKeychainGetStatus(keychain, &state) == errSecSuccess && (state & kSecUnlockStateStatus);
}
QT_WARNING_POP

// Each edition keeps its own items. The original Swift Player's item has the same service as
// the release build's for OpenSubtitles, but this account.
static const CFStringRef originalAccount = CFSTR("credentials");

static CFStringRef account(Service service) { return service == Service::SubDL ? CFSTR("SubDL") : CFSTR("OpenSubtitles"); }

static CFMutableDictionaryRef keychainQuery(const QString &credential, Service service, CFStringRef account) {
    auto query = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                           &kCFTypeDictionaryValueCallBacks);
    const auto name = (credential + (service == Service::SubDL ? ".subdl" : ".opensubtitles")).toCFString();
    CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query, kSecAttrService, name);
    CFDictionarySetValue(query, kSecAttrAccount, account);
    CFRelease(name);
    if (keychain) {
        const void *only[] = {keychain};
        const auto list = CFArrayCreate(nullptr, only, 1, &kCFTypeArrayCallBacks);
        CFDictionarySetValue(query, kSecMatchSearchList, list);
        CFRelease(list);
    }
    return query;
}

// The name Keychain Access shows. Without one it shows the service.
static CFMutableDictionaryRef named(Service service) {
    auto attributes = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                &kCFTypeDictionaryValueCallBacks);
    const auto label = ::label(service).toCFString();
    CFDictionarySetValue(attributes, kSecAttrLabel, label);
    CFRelease(label);
    return attributes;
}

Found read(const QString &credential, Service service, QByteArray &data) {
    const QMutexLocker lock(&access);
    auto query = keychainQuery(credential, service, account(service));
    CFDictionarySetValue(query, kSecReturnData, kCFBooleanTrue);
    CFTypeRef result = nullptr;
    const OSStatus status = SecItemCopyMatching(query, &result);
    CFRelease(query);
    if (status != errSecSuccess) return status == errSecItemNotFound ? Found::No : Found::Failed;
    data = QByteArray::fromCFData(static_cast<CFDataRef>(result));
    CFRelease(result);
    return Found::Yes;
}

static bool erase(const QString &credential, Service service, CFStringRef account) {
    auto query = keychainQuery(credential, service, account);
    const OSStatus status = SecItemDelete(query);
    CFRelease(query);
    return status == errSecSuccess || status == errSecItemNotFound;
}

bool write(const QString &credential, Service service, const QByteArray &data) {
    const QMutexLocker lock(&access);
    if (data.isEmpty()) return erase(credential, service, account(service));
    auto query = keychainQuery(credential, service, account(service));
    CFDataRef value = data.toCFData();
    auto attributes = named(service);
    CFDictionarySetValue(attributes, kSecValueData, value);
    OSStatus status = SecItemUpdate(query, attributes);
    if (status == errSecItemNotFound) {
        CFDictionarySetValue(query, kSecValueData, value);
        CFDictionarySetValue(query, kSecAttrLabel, CFDictionaryGetValue(attributes, kSecAttrLabel));
        if (keychain) {
            CFDictionaryRemoveValue(query, kSecMatchSearchList);
            CFDictionarySetValue(query, kSecUseKeychain, keychain);
        }
        status = SecItemAdd(query, nullptr);
    }
    CFRelease(attributes);
    CFRelease(query);
    CFRelease(value);
    return status == errSecSuccess;
}

// macOS lets Player delete an item that another app of the same name made, such as an earlier
// Player.app. It refuses when the user renamed one of them, and the item stays.
bool forget(const QString &credential, Service service) {
    const Quiet quiet;
    return unlocked() && erase(credential, service, account(service));
}

static bool forgetOriginal() {
    const Quiet quiet;
    return unlocked() && erase(Profile::release().credential, Service::OpenSubtitles, originalAccount);
}

// Names the SubDL item 1.11.0 saved. It leaves the key alone and doesn't read it, because a
// build other than the one that saved it would need permission for that.
static bool nameSubdl() {
    const Quiet quiet;
    if (!unlocked()) return false;
    auto query = keychainQuery(Profile::credential(), Service::SubDL, account(Service::SubDL));
    auto attributes = named(Service::SubDL);
    const OSStatus status = SecItemUpdate(query, attributes);
    CFRelease(attributes);
    CFRelease(query);
    return status == errSecSuccess || status == errSecItemNotFound;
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
    return secretTool(credential, service, {"store", "--label=" + label(service)}, nullptr, data);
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

// Set by versions up to 1.10 while the credential store held an OpenSubtitles key.
static const auto oldStoredKey = QStringLiteral("openSubtitles/credentialStored");

#if defined(Q_OS_MACOS)
// 1.11.0 already cleared that setting, so the rest of the clean-up has one of its own. It holds
// the credential's name, because Player Dev copies the release build's settings.
static const auto tidiedKey = QStringLiteral("subdl/keychainTidied");

bool tidyDue(const QSettings &settings) {
    return settings.value(oldStoredKey).toBool() || settings.value(tidiedKey).toString() != Profile::credential();
}
#else
bool tidyDue(const QSettings &settings) { return settings.value(oldStoredKey).toBool(); }
#endif

void setTidied(QSettings &settings) {
    settings.remove(oldStoredKey);
#if defined(Q_OS_MACOS)
    settings.setValue(tidiedKey, Profile::credential());
#endif
}

// Player also clears the profile it replaced, and on macOS the original app's item. The original
// Linux app had no online subtitles. Player Dev leaves everything that isn't its own alone.
bool tidy() {
    bool done = forget(Profile::credential(), Service::OpenSubtitles);
    if (Profile::movesCredentials())
        for (const auto &earlier : Profile::credentialFallbacks()) done = forget(earlier, Service::OpenSubtitles) && done;
#if defined(Q_OS_MACOS)
    if (!Profile::isDev()) done = forgetOriginal() && done;
    done = nameSubdl() && done;
#endif
    return done;
}
}
