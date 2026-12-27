#include "SubtitleStore.h"
#include "Profile.h"
#include <QCoreApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <QUuid>
#ifdef Q_OS_MACOS
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <Security/Security.h>
#endif

#define CHECK(expr) do { if (!(expr)) { qCritical("Failed at line %d: %s", __LINE__, #expr); return false; } } while (false)

using namespace SubtitleStore;

namespace {
bool check(const QString &credential, const QString &neighbor) {
    QByteArray data;
    CHECK(read(credential, Service::SubDL, data) == Found::No);
    CHECK(write(credential, Service::OpenSubtitles, R"({"key":"old","token":"old"})") && write(neighbor, Service::OpenSubtitles, "neighbor"));
    CHECK(save("first-key") && load(data) && data == "first-key");
    CHECK(save("second-key") && load(data) && data == "second-key");
    // Forgetting OpenSubtitles leaves the SubDL key and every other credential alone.
    CHECK(tidy() && read(credential, Service::OpenSubtitles, data) == Found::No);
    CHECK(load(data) && data == "second-key");
    CHECK(read(neighbor, Service::OpenSubtitles, data) == Found::Yes && data == "neighbor");
    CHECK(tidy());
    CHECK(save({}) && !load(data) && save({}));
    return true;
}

#ifdef Q_OS_MACOS
QT_WARNING_PUSH
QT_WARNING_DISABLE_DEPRECATED
const QByteArray password = "test";
const QString original = QStringLiteral("credentials");
const auto playerOld = QStringLiteral("com.406labs.player.opensubtitles"), playerNew = QStringLiteral("com.406labs.player.subdl"),
    devNew = QStringLiteral("com.406labs.player.dev.subdl");

// One item of one keychain, without its secret unless asked.
CFMutableDictionaryRef item(SecKeychainRef keychain, const QString &service, const QString &account) {
    auto query = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    const auto name = service.toCFString(), user = account.toCFString();
    const void *only[] = {keychain};
    const auto list = CFArrayCreate(nullptr, only, 1, &kCFTypeArrayCallBacks);
    CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query, kSecAttrService, name);
    CFDictionarySetValue(query, kSecAttrAccount, user);
    CFDictionarySetValue(query, kSecMatchSearchList, list);
    for (CFTypeRef used : {CFTypeRef(name), CFTypeRef(user), CFTypeRef(list)}) CFRelease(used);
    return query;
}

// A keychain that only these tests know about. It's never the default or in the search list.
struct Keychain {
    QTemporaryDir directory;
    const QString path = directory.filePath("test.keychain-db");
    SecKeychainRef ref = nullptr;
    QSettings settings{directory.filePath("settings.ini"), QSettings::IniFormat};

    Keychain() {
        if (SecKeychainCreate(QFile::encodeName(path), password.size(), password, false, nullptr, &ref) != errSecSuccess) qFatal("No test keychain");
        useKeychain(ref);
    }
    ~Keychain() { CFRelease(ref); }
    bool lock() { return SecKeychainLock(ref) == errSecSuccess; }
    bool unlock() { return SecKeychainUnlock(ref, password.size(), password.constData(), true) == errSecSuccess; }
    // The name Keychain Access shows, "missing" without an item.
    QString label(const QString &service, const QString &account) {
        auto query = item(ref, service, account);
        CFDictionarySetValue(query, kSecReturnAttributes, kCFBooleanTrue);
        CFTypeRef found = nullptr;
        const auto status = SecItemCopyMatching(query, &found);
        CFRelease(query);
        if (status != errSecSuccess) return QStringLiteral("missing");
        const auto label = static_cast<CFStringRef>(CFDictionaryGetValue(static_cast<CFDictionaryRef>(found), kSecAttrLabel));
        const auto text = label ? QString::fromCFString(label) : QString();
        CFRelease(found);
        return text;
    }
    bool has(const QString &service, const QString &account) { return label(service, account) != "missing"; }
};

// A copy of this program with a signature of its own, as the original app and every earlier
// Player.app are to the current one.
class Earlier {
    QTemporaryDir directory;
    const QString path = directory.filePath(QFileInfo(QCoreApplication::applicationFilePath()).fileName());
public:
    bool sign() {
        return QFile::copy(QCoreApplication::applicationFilePath(), path) &&
            QProcess::execute("/usr/bin/codesign", {"--force", "--sign", "-", "--identifier", "com.example.earlier", path}) == 0;
    }
    QByteArray run(const QStringList &arguments) {
        QProcess process;
        process.start(path, arguments);
        if (!process.waitForFinished(20000) || process.exitCode()) return "failed";
        return process.readAllStandardOutput();
    }
    bool save(const Keychain &keychain, const QString &service, const QString &account, const QString &secret) {
        return run({"earlier-save", keychain.path, service, account, secret}).isEmpty();
    }
    QByteArray read(const Keychain &keychain, const QString &service, const QString &account) {
        return run({"earlier-read", keychain.path, service, account});
    }
};

int earlier(const QStringList &arguments) {
    SecKeychainRef keychain = nullptr;
    if (arguments.size() < 5 || SecKeychainOpen(QFile::encodeName(arguments[2]), &keychain) != errSecSuccess) return 1;
    auto query = item(keychain, arguments[3], arguments[4]);
    if (arguments[1] == "earlier-save") {
        const auto secret = arguments.value(5).toUtf8().toCFData();
        CFDictionaryRemoveValue(query, kSecMatchSearchList);
        CFDictionarySetValue(query, kSecUseKeychain, keychain);
        CFDictionarySetValue(query, kSecValueData, secret);
        return SecItemAdd(query, nullptr) == errSecSuccess ? 0 : 1;
    }
    CFDictionarySetValue(query, kSecReturnData, kCFBooleanTrue);
    CFTypeRef found = nullptr;
    if (SecItemCopyMatching(query, &found) != errSecSuccess) return 1;
    const auto data = QByteArray::fromCFData(static_cast<CFDataRef>(found));
    return fwrite(data.constData(), 1, data.size(), stdout) == size_t(data.size()) ? 0 : 1;
}

// Someone who already ran 1.11.0, so nothing says an OpenSubtitles key is left.
bool checkAfter111(Earlier &app) {
    Keychain keychain;
    CHECK(app.save(keychain, playerOld, original, "login") && app.save(keychain, playerNew, "SubDL", "key-of-1.11"));
    CHECK(app.save(keychain, "com.example.other", original, "other"));
    CHECK(keychain.label(playerNew, "SubDL") == playerNew);
    CHECK(tidyDue(keychain.settings));
    CHECK(tidy());
    CHECK(!keychain.has(playerOld, original));
    CHECK(keychain.label(playerNew, "SubDL") == "Player SubDL");
    CHECK(app.read(keychain, playerNew, "SubDL") == "key-of-1.11");
    CHECK(app.read(keychain, "com.example.other", original) == "other");
    setTidied(keychain.settings);
    // Only once, also after a restart.
    keychain.settings.sync();
    CHECK(!tidyDue(QSettings(keychain.settings.fileName(), QSettings::IniFormat)));
    return true;
}

bool checkAfter110(Earlier &app) {
    Keychain keychain;
    keychain.settings.setValue("openSubtitles/credentialStored", true);
    CHECK(app.save(keychain, playerOld, original, "login") && app.save(keychain, playerOld, "OpenSubtitles", "old"));
    CHECK(tidyDue(keychain.settings) && tidy());
    CHECK(!keychain.has(playerOld, original) && !keychain.has(playerOld, "OpenSubtitles"));
    setTidied(keychain.settings);
    CHECK(!tidyDue(keychain.settings) && !keychain.settings.contains("openSubtitles/credentialStored"));
    return true;
}

bool checkLocked(Earlier &app) {
    Keychain keychain;
    CHECK(app.save(keychain, playerOld, original, "login") && app.save(keychain, playerNew, "SubDL", "key"));
    CHECK(keychain.lock() && !tidy() && tidyDue(keychain.settings));
    CHECK(keychain.unlock() && app.read(keychain, playerOld, original) == "login");
    CHECK(tidy() && !keychain.has(playerOld, original) && keychain.label(playerNew, "SubDL") == "Player SubDL");
    CHECK(app.read(keychain, playerNew, "SubDL") == "key");
    return true;
}

bool checkNothingSaved() {
    Keychain keychain;
    // Player has to be able to ask again afterwards. Nothing here could make it ask.
    SecKeychainSetUserInteractionAllowed(true);
    const bool done = tidy();
    Boolean asks = false;
    SecKeychainGetUserInteractionAllowed(&asks);
    SecKeychainSetUserInteractionAllowed(false);
    CHECK(done && asks && tidyDue(keychain.settings));
    CHECK(!keychain.has(playerOld, original) && !keychain.has(playerNew, "SubDL"));
    return true;
}

bool checkNames() {
    Keychain keychain;
    QByteArray data;
    CHECK(save("first") && keychain.label(playerNew, "SubDL") == "Player SubDL");
    CHECK(save("second") && keychain.label(playerNew, "SubDL") == "Player SubDL");
    CHECK(tidy() && load(data) && data == "second");
    return true;
}

bool checkDev(Earlier &app) {
    Keychain keychain;
    // Player Dev copies the settings of a Player that's done.
    setTidied(keychain.settings);
    CHECK(!tidyDue(keychain.settings));
    Profile::apply(Profile::dev());
    CHECK(tidyDue(keychain.settings));
    CHECK(app.save(keychain, playerOld, original, "login") && app.save(keychain, playerOld, "OpenSubtitles", "old"));
    CHECK(app.save(keychain, playerNew, "SubDL", "key") && app.save(keychain, devNew, "SubDL", "dev-key"));
    CHECK(tidy());
    CHECK(app.read(keychain, playerOld, original) == "login" && app.read(keychain, playerOld, "OpenSubtitles") == "old");
    CHECK(app.read(keychain, playerNew, "SubDL") == "key" && keychain.label(playerNew, "SubDL") == playerNew);
    CHECK(app.read(keychain, devNew, "SubDL") == "dev-key" && keychain.label(devNew, "SubDL") == "Player Dev SubDL");
    return true;
}

// Part of CTest: every step uses a temporary keychain, and nothing can ask for a password.
int run() {
    SecKeychainSetUserInteractionAllowed(false);
    const auto arguments = QCoreApplication::arguments();
    if (arguments.value(1).startsWith("earlier-")) return earlier(arguments);
    const QTemporaryDir home;
    // The search list and the default keychain are settings in the home folder.
    qputenv("HOME", QFile::encodeName(home.path()));
    Earlier app;
    if (!home.isValid() || !app.sign()) return 1;
    int failures = 0;
    const auto report = [&](const char *name, auto &&step) {
        Profile::apply(Profile::release());
        const bool passed = step();
        qInfo("%s %s", passed ? "PASS" : "FAIL", name);
        failures += !passed;
    };
    report("credentials are saved, replaced and forgotten", [] {
        const Keychain keychain;
        return check(Profile::credential(), "com.example.neighbor");
    });
    report("the original app's entry goes once for someone already on 1.11.0", [&] { return checkAfter111(app); });
    report("an upgrade from 1.10 clears both entries", [&] { return checkAfter110(app); });
    report("a locked keychain waits", [&] { return checkLocked(app); });
    report("nothing saved is fine", checkNothingSaved);
    report("the SubDL key has a readable name", checkNames);
    report("Player Dev only touches its own", [&] { return checkDev(app); });
    return failures ? 1 : 0;
}
QT_WARNING_POP
#else
// Not part of CTest, because a machine without a desktop session has no credential store. Uses
// the real one, under names no edition of Player has.
//   subtitle-store-tests                 every step, with names made up for this run
//   subtitle-store-tests old <name>      saves an old key, to lock the store afterwards
//   subtitle-store-tests locked <name>   the old key has to wait, without a password prompt
//   subtitle-store-tests forget <name>   once unlocked, the old key goes
int run() {
    const auto arguments = QCoreApplication::arguments();
    const auto mode = arguments.value(1), given = arguments.value(2);
    const auto name = "com.406labs.player.store-test." + (given.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : given);
    auto identity = Profile::release();
    identity.credential = name;
    Profile::apply(identity);
    if (!Profile::credentialFallbacks().isEmpty()) return 1;
    if (!mode.isEmpty()) {
        QByteArray data;
        const bool passed = mode == "old" ? write(name, Service::OpenSubtitles, "old")
            : mode == "locked" ? !tidy()
            : mode == "forget" && tidy() && read(name, Service::OpenSubtitles, data) == Found::No;
        qInfo("%s %s", passed ? "PASS" : "FAIL", qPrintable(mode));
        return passed ? 0 : 1;
    }
    const auto neighbor = name + ".neighbor";
    const bool passed = check(name, neighbor);
    for (const auto &credential : {name, neighbor})
        for (auto service : {Service::SubDL, Service::OpenSubtitles}) write(credential, service, {});
    if (passed) qInfo("PASS credentials are saved, replaced and forgotten");
    return passed ? 0 : 1;
}
#endif
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run();
}
