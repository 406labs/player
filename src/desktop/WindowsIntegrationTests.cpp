#include "WindowsIntegration.h"
#include "Installation.h"
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QUuid>
#include <qt_windows.h>
#include <shobjidl.h>
#include <string>
#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

namespace {
// Use a scratch key, never the real Software\Classes.
const QString root = "Software\\406labs\\PlayerIntegrationTests\\" + QUuid::createUuid().toString(QUuid::WithoutBraces);

std::wstring wide(const QString &text) { return text.toStdWString(); }

bool exists(const QString &key) {
    HKEY handle = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, wide(key).c_str(), 0, KEY_READ, &handle) != ERROR_SUCCESS) return false;
    RegCloseKey(handle);
    return true;
}

bool hasValue(const QString &key, const QString &name) {
    return RegGetValueW(HKEY_CURRENT_USER, wide(key).c_str(), wide(name).c_str(), RRF_RT_REG_SZ,
                        nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

QString value(const QString &key, const QString &name = {}) {
    const auto path = wide(key), label = wide(name);
    wchar_t data[2048] = {};
    DWORD bytes = sizeof data;
    if (RegGetValueW(HKEY_CURRENT_USER, path.c_str(), name.isEmpty() ? nullptr : label.c_str(), RRF_RT_REG_SZ,
                     nullptr, data, &bytes) != ERROR_SUCCESS) return {};
    return QString::fromWCharArray(data);
}

bool write(const QString &key, const QString &name, const QString &data) {
    const auto path = wide(key), label = wide(name), text = wide(data);
    return RegSetKeyValueW(HKEY_CURRENT_USER, path.c_str(), name.isEmpty() ? nullptr : label.c_str(), REG_SZ,
                           text.c_str(), DWORD((text.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

bool touch(const QString &path) {
    QFile file(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly);
}

struct Cleanup {
    ~Cleanup() {
        RegDeleteTreeW(HKEY_CURRENT_USER, wide(root).c_str());
        // Fails harmlessly while another run still has a key there.
        RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\406labs\\PlayerIntegrationTests");
        RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\406labs");
    }
};
}

int main() {
    Cleanup cleanup;
    QTemporaryDir dir;
    CHECK(dir.isValid() && WindowsIntegration::supported());
    for (bool dev : {true, false}) {
        WindowsIntegration::identifyProcess(dev);
        PWSTR id = nullptr;
        CHECK(SUCCEEDED(GetCurrentProcessExplicitAppUserModelID(&id)));
        const auto actual = QString::fromWCharArray(id);
        CoTaskMemFree(id);
        CHECK(actual == (dev ? "406labs.Player.Dev" : "406labs.Player"));
    }
    const auto classes = root + "\\Classes";
    const auto app = classes + "\\Applications\\player.exe";
    const auto legacy = classes + "\\Applications\\player-qt.exe";
    const auto menu = dir.filePath("Start Menu/Programs");
    const auto first = dir.filePath("Portable Player/player.exe");
    const auto moved = dir.filePath("Moved Player/player.exe");
    CHECK(touch(first));
    // Windows lists its own apps for .mp4. Those entries and the default must survive.
    CHECK(write(classes + "\\.mp4", {}, "Other.mp4") && write(classes + "\\.mp4\\OpenWithProgids", "Other.mp4", {}));
    const QString progId = WindowsIntegration::legacyProgId;
    const QString videoId = WindowsIntegration::videoProgId;
    const auto video = classes + "\\" + videoId;
    const auto type = classes + "\\" + progId;
    const QString audioId = WindowsIntegration::audioProgId;
    const auto audio = classes + "\\" + audioId;
    const auto provider = classes + "\\CLSID\\" + WindowsIntegration::thumbnailClass;
    const auto slot = WindowsIntegration::thumbnailSlot;
    CHECK(write(classes + "\\.wav" + slot, {}, "Existing provider"));

    const auto registeredTo = [&] { return value(app + "\\shell\\open\\command"); };
    const auto commandFor = [](const QString &exe) { return "\"" + QDir::toNativeSeparators(exe) + "\" \"%1\""; };

    // The first normal launch registers this copy.
    WindowsIntegration integration({root, menu, first});
    const auto choice = root + "\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.mp4\\UserChoice";
    CHECK(write(choice, "ProgId", "Other.mp4"));
    CHECK(!integration.registered());
    // A preview copy registered itself as player-qt.exe. Registering clears that entry.
    CHECK(write(legacy, "FriendlyAppName", "Player") && write(legacy + "\\shell\\open\\command", {}, commandFor(first)));
    integration.ensure();
    CHECK(integration.registered() && QFile::exists(menu + "/Player.lnk") && !exists(legacy));
    // The shell maps Player's windows and media session to this shortcut by its ID.
    CHECK(WindowsIntegration::shortcutAppUserModelId(menu + "/Player.lnk") == WindowsIntegration::appUserModelId);
    CHECK(value(app, "FriendlyAppName") == "Player" && value(app, "PlayerRevision") == WindowsIntegration::revision);
    CHECK(registeredTo() == commandFor(first));
    const auto apps = root + "\\RegisteredApplications";
    const auto capabilities = root + "\\406labs\\Player\\Capabilities";
    CHECK(value(apps, "Player") == capabilities);
    CHECK(integration.settingsUrl() == "ms-settings:defaultapps?registeredAppUser=Player");
    for (const auto &ext : {".mp4", ".mkv", ".mov", ".webm", ".avi"})
        CHECK(value(capabilities + "\\FileAssociations", ext) == videoId);
    for (const auto &ext : {".mp3", ".m4a", ".flac", ".ogg", ".wav"})
        CHECK(value(capabilities + "\\FileAssociations", ext) == audioId);
    CHECK(value(audio + slot) == WindowsIntegration::thumbnailClass);
    CHECK(value(type + slot) == WindowsIntegration::thumbnailClass);
    CHECK(!exists(video + slot) && !exists(classes + "\\.mp3" + slot) && !exists(classes + "\\.mp4" + slot));
    CHECK(value(video + "\\shell\\open\\command") == commandFor(first));
    CHECK(value(video, "TypeOverlay") == value(type, "TypeOverlay"));
    CHECK(value(classes + "\\.wav" + slot) == "Existing provider");
    CHECK(value(audio + "\\shell\\open\\command") == commandFor(first));
    CHECK(value(audio, "TypeOverlay") == value(type, "TypeOverlay"));
    CHECK(value(provider + "\\InprocServer32") ==
          QDir::toNativeSeparators(dir.filePath("Portable Player/player-audio-thumbnail.dll")));
    CHECK(value(provider + "\\InprocServer32", "ThreadingModel") == "Apartment");
    CHECK(!hasValue(capabilities + "\\FileAssociations", ".ts"));
    // The shell's answer must be independent of stale Explorer values. Change
    // only the scratch key, leaving the actual desktop's defaults untouched.
    const auto current = integration.chosenFor(".mp4");
    CHECK(current.has_value());
    CHECK(value(choice, "ProgId") == "Other.mp4");
    CHECK(write(choice, "ProgId", progId) && integration.chosenFor(".mp4") == current);
    CHECK(WindowsIntegration::chosenFor(".player-" + QUuid::createUuid().toString(QUuid::WithoutBraces)) == false);
    CHECK(value(app + "\\DefaultIcon") == "\"" + QDir::toNativeSeparators(first) + "\",0");
    CHECK(value(type, "TypeOverlay") == "\"" + QDir::toNativeSeparators(first) + "\",-1");
    CHECK(!hasValue(classes + "\\.mp4", "TypeOverlay") && !hasValue(classes + "\\Other.mp4", "TypeOverlay"));
    for (const auto &suffix : {"mkv", "mp4", "mov", "webm", "mp3", "flac", "m2ts"})
        CHECK(hasValue(app + "\\SupportedTypes", QStringLiteral(".") + suffix));
    CHECK(!hasValue(app + "\\SupportedTypes", ".ts"));
    // Windows 11 builds its Open with menu from OpenWithProgids.
    CHECK(value(type + "\\shell\\open\\command") == commandFor(first));
    CHECK(value(type + "\\shell\\open", "FriendlyAppName") == "Player");
    for (const auto &suffix : {"mkv", "mp4", "m2ts"})
        CHECK(hasValue(classes + "\\." + suffix + "\\OpenWithProgids", videoId));
    for (const auto &suffix : {"mp3", "m4a", "aac", "flac", "ogg", "wav", "opus", "aiff"})
        CHECK(hasValue(classes + "\\." + suffix + "\\OpenWithProgids", audioId));
    CHECK(!exists(classes + "\\.ts"));
    // Never become the default: leave each suffix's default value alone.
    CHECK(value(classes + "\\.mkv").isEmpty() && value(classes + "\\.mp4") == "Other.mp4");
    CHECK(hasValue(classes + "\\.mp4\\OpenWithProgids", "Other.mp4"));

    // Later launches leave an up-to-date registration alone. install() would drop the marker.
    CHECK(write(app, "Marker", "kept"));
    integration.ensure();
    CHECK(value(app, "Marker") == "kept");
    // An older revision or a missing piece is rewritten.
    CHECK(write(app, "PlayerRevision", "4") && write(type, "TypeOverlay", ""));
    integration.ensure();
    CHECK(value(type, "TypeOverlay") == "\"" + QDir::toNativeSeparators(first) + "\",-1");
    CHECK(value(app, "Marker").isEmpty() && value(app, "PlayerRevision") == WindowsIntegration::revision);
    CHECK(QFile::remove(menu + "/Player.lnk"));
    integration.ensure();
    CHECK(QFile::exists(menu + "/Player.lnk"));

    // A second copy leaves a working registration alone.
    CHECK(touch(moved));
    WindowsIntegration other({root, menu, moved});
    other.ensure();
    CHECK(other.settingsUrl().isEmpty());
    CHECK(write(app, "PlayerRevision", "3"));
    other.ensure();
    CHECK(registeredTo() == commandFor(first));
    // A newer version takes over a registration an older version wrote, such as one
    // without the shortcut's AppUserModelID, and the older copy leaves it alone.
    CHECK(write(app, "PlayerRevision", "1"));
    other.ensure();
    CHECK(registeredTo() == commandFor(moved) && value(app, "PlayerRevision") == WindowsIntegration::revision);
    CHECK(WindowsIntegration::shortcutAppUserModelId(menu + "/Player.lnk") == WindowsIntegration::appUserModelId);
    integration.install();
    CHECK(registeredTo() == commandFor(first));
    other.ensure();
    CHECK(registeredTo() == commandFor(first));

    // When the registered copy is gone, the next launch takes over.
    CHECK(QFile::remove(first));
    other.ensure();
    CHECK(registeredTo() == commandFor(moved) && value(type + "\\shell\\open\\command") == commandFor(moved));
    CHECK(value(type, "TypeOverlay") == "\"" + QDir::toNativeSeparators(moved) + "\",-1");
    CHECK(QFile::exists(menu + "/Player.lnk"));

    // The Windows Installer package is generated from this list, so it must match install().
    const auto values = other.registryValues();
    CHECK(values.size() > 20 && values.last().name == "PlayerRevision");
    for (const auto &entry : values)
        CHECK(hasValue(entry.key, entry.name) && value(entry.key, entry.name) == entry.data);

    // An installed copy leaves registration to its package. It keeps a working portable
    // copy's registration, clears one whose copy is gone, and never registers itself.
    const auto installedExe = dir.filePath("Installed Player/player.exe");
    CHECK(touch(installedExe) && touch(dir.filePath("Installed Player/") + installedMarker));
    WindowsIntegration installed({root, menu, installedExe});
    installed.ensure();
    CHECK(registeredTo() == commandFor(moved) && QFile::exists(menu + "/Player.lnk"));
    CHECK(QFile::remove(moved));
    installed.ensure();
    CHECK(!installed.registered() && !exists(app) && !QFile::exists(menu + "/Player.lnk"));
    installed.ensure();
    CHECK(!installed.registered());
    CHECK(touch(moved));
    other.ensure();
    CHECK(registeredTo() == commandFor(moved));

    CHECK(write(apps, "Other", "Other\\Capabilities"));
    CHECK(other.remove() && !other.registered());
    CHECK(!hasValue(apps, "Player") && !exists(capabilities) && hasValue(apps, "Other"));
    CHECK(value(choice, "ProgId") == progId);
    CHECK(!exists(app) && !exists(type) && !QFile::exists(menu + "/Player.lnk"));
    CHECK(!exists(audio) && !exists(video) && !exists(provider));
    CHECK(value(classes + "\\.wav" + slot) == "Existing provider");
    // Keys Player created are gone. Other apps' entries stay.
    CHECK(!exists(classes + "\\.mkv") && !exists(classes + "\\.mp3"));
    CHECK(value(classes + "\\.mp4") == "Other.mp4" && hasValue(classes + "\\.mp4\\OpenWithProgids", "Other.mp4"));
    CHECK(!hasValue(classes + "\\.mp4\\OpenWithProgids", progId));
    CHECK(!hasValue(classes + "\\.mp4\\OpenWithProgids", videoId));
    CHECK(other.remove());
}
