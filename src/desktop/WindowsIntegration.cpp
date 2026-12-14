#include "WindowsIntegration.h"
#include "MediaTypes.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <string>
#endif

namespace {
#ifdef Q_OS_WIN
std::wstring wide(const QString &text) { return QDir::toNativeSeparators(text).toStdWString(); }

bool keyExists(const QString &key) {
    HKEY handle = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, wide(key).c_str(), 0, KEY_READ, &handle) != ERROR_SUCCESS) return false;
    RegCloseKey(handle);
    return true;
}

bool deleteKey(const QString &key) {
    const auto status = RegDeleteTreeW(HKEY_CURRENT_USER, wide(key).c_str());
    return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
}

// Deletes a key only when nothing else is left in it, such as another app's Open with entry.
bool deleteIfEmpty(const QString &key) {
    HKEY handle = nullptr;
    const auto path = wide(key);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, KEY_READ, &handle) != ERROR_SUCCESS) return true;
    DWORD subkeys = 0, values = 0;
    const bool empty = RegQueryInfoKeyW(handle, nullptr, nullptr, nullptr, &subkeys, nullptr, nullptr, &values,
                                        nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS && !subkeys && !values;
    RegCloseKey(handle);
    return !empty || RegDeleteKeyW(HKEY_CURRENT_USER, path.c_str()) == ERROR_SUCCESS;
}

bool deleteValue(const QString &key, const QString &name) {
    const auto status = RegDeleteKeyValueW(HKEY_CURRENT_USER, wide(key).c_str(), name.toStdWString().c_str());
    return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
}

bool writeString(const QString &key, const QString &name, const QString &value) {
    const auto path = wide(key), label = name.toStdWString(), data = value.toStdWString();
    return RegSetKeyValueW(HKEY_CURRENT_USER, path.c_str(), name.isEmpty() ? nullptr : label.c_str(), REG_SZ,
        data.c_str(), DWORD((data.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

QString readString(const QString &key) {
    const auto path = wide(key);
    DWORD bytes = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, path.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS)
        return {};
    std::wstring data(bytes / sizeof(wchar_t) + 1, L'\0');
    if (RegGetValueW(HKEY_CURRENT_USER, path.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, data.data(), &bytes) != ERROR_SUCCESS)
        return {};
    return QString::fromWCharArray(data.c_str());
}

bool writeShortcut(const QString &path, const QString &target) {
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool saved = false;
    IShellLinkW *link = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))) {
        const auto program = wide(target), folder = wide(QFileInfo(target).absolutePath());
        IPersistFile *file = nullptr;
        saved = SUCCEEDED(link->SetPath(program.c_str())) && SUCCEEDED(link->SetWorkingDirectory(folder.c_str()))
            && SUCCEEDED(link->SetDescription(L"Player")) && SUCCEEDED(link->SetIconLocation(program.c_str(), 0))
            && SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file)))
            && SUCCEEDED(file->Save(wide(path).c_str(), TRUE));
        if (file) file->Release();
        link->Release();
    }
    if (SUCCEEDED(apartment)) CoUninitialize();
    return saved;
}

void announce() { SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr); }
#endif
}

WindowsIntegration::Locations WindowsIntegration::userLocations() {
    return {QStringLiteral("Software\\Classes"),
            QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation),
            QCoreApplication::applicationFilePath()};
}

QStringList WindowsIntegration::shellSuffixes() {
    auto suffixes = mediaSuffixes();
    // .ts is far more often TypeScript than an MPEG transport stream.
    suffixes.removeAll(QStringLiteral("ts"));
    return suffixes;
}

WindowsIntegration::WindowsIntegration(Locations locations, QObject *parent)
    : QObject(parent), where(std::move(locations)) {}

bool WindowsIntegration::supported() {
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

QString WindowsIntegration::applicationKey() const {
    return where.classes + "\\Applications\\" + QFileInfo(where.executable).fileName();
}

QString WindowsIntegration::progIdKey() const {
    return where.classes + "\\" + progId;
}

QString WindowsIntegration::openWithKey(const QString &suffix) const {
    return where.classes + "\\." + suffix + "\\OpenWithProgids";
}

QString WindowsIntegration::shortcut() const {
    return where.startMenu + "/Player.lnk";
}

QString WindowsIntegration::command() const {
    return QStringLiteral("\"%1\" \"%2\"").arg(QDir::toNativeSeparators(where.executable), QStringLiteral("%1"));
}

bool WindowsIntegration::registered() const {
#ifdef Q_OS_WIN
    return keyExists(applicationKey()) || keyExists(progIdKey()) || QFile::exists(shortcut());
#else
    return false;
#endif
}

void WindowsIntegration::finish(const QString &problem) {
    failure = problem;
    emit changed();
}

bool WindowsIntegration::unregister() {
#ifdef Q_OS_WIN
    bool ok = deleteKey(applicationKey()) && deleteKey(progIdKey());
    // Cover every suffix any version registered. Keep other apps' entries and defaults.
    for (const auto &suffix : mediaSuffixes()) {
        const auto key = openWithKey(suffix);
        ok = deleteValue(key, progId) && deleteIfEmpty(key) && deleteIfEmpty(where.classes + "\\." + suffix) && ok;
    }
    return (!QFile::exists(shortcut()) || QFile::remove(shortcut())) && ok;
#else
    return true;
#endif
}

void WindowsIntegration::install() {
#ifdef Q_OS_WIN
    const auto key = applicationKey(), type = progIdKey();
    const auto icon = "\"" + QDir::toNativeSeparators(where.executable) + "\",0";
    // Start clean so suffixes dropped in later versions do not linger.
    bool ok = unregister()
        && writeString(key, "FriendlyAppName", "Player")
        && writeString(key + "\\DefaultIcon", {}, icon)
        && writeString(key + "\\shell\\open\\command", {}, command())
        // Windows 11 lists only OpenWithProgids entries in the Open with menu.
        && writeString(type, {}, tr("Player media file"))
        && writeString(type + "\\DefaultIcon", {}, icon)
        && writeString(type + "\\shell\\open", "FriendlyAppName", "Player")
        && writeString(type + "\\shell\\open\\command", {}, command());
    for (const auto &suffix : shellSuffixes()) {
        ok = ok && writeString(key + "\\SupportedTypes", "." + suffix, {})
            && writeString(openWithKey(suffix), progId, {});
    }
    ok = ok && QDir().mkpath(where.startMenu) && writeShortcut(shortcut(), where.executable);
    if (!ok) unregister();
    announce();
    finish(ok ? QString() : tr("Couldn’t add Player to the Start menu and Open with."));
#endif
}

void WindowsIntegration::remove() {
#ifdef Q_OS_WIN
    const bool ok = unregister();
    announce();
    finish(ok ? QString() : tr("Couldn’t remove Player from the Start menu and Open with."));
#endif
}

void WindowsIntegration::refresh() {
#ifdef Q_OS_WIN
    const auto key = applicationKey();
    if (!keyExists(key)) return;
    const auto current = readString(key + "\\shell\\open\\command").section('"', 1, 1);
    // Leave another working copy registered. Updates keep the folder path, so they never trigger this.
    if (!current.isEmpty() && QFileInfo(current).isFile()) return;
    install();
#endif
}
