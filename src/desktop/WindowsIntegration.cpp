#include "WindowsIntegration.h"
#include "Installation.h"
#include "MediaTypes.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <propkey.h>
#include <propvarutil.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <string>
#endif

namespace {
// Advertise distinct types for new choices. Never write shared suffix handlers.
QString association(const QString &suffix) {
    return audioSuffixes().contains(suffix) ? WindowsIntegration::audioProgId : WindowsIntegration::videoProgId;
}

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

QString readString(const QString &key, const QString &name = {}, HKEY root = HKEY_CURRENT_USER) {
    const auto path = wide(key), label = name.toStdWString();
    const wchar_t *value = name.isEmpty() ? nullptr : label.c_str();
    DWORD bytes = 0;
    if (RegGetValueW(root, path.c_str(), value, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS)
        return {};
    std::wstring data(bytes / sizeof(wchar_t) + 1, L'\0');
    if (RegGetValueW(root, path.c_str(), value, RRF_RT_REG_SZ, nullptr, data.data(), &bytes) != ERROR_SUCCESS)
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
        IPropertyStore *properties = nullptr;
        PROPVARIANT id;
        PropVariantInit(&id);
        saved = SUCCEEDED(link->SetPath(program.c_str())) && SUCCEEDED(link->SetWorkingDirectory(folder.c_str()))
            && SUCCEEDED(link->SetDescription(L"Player")) && SUCCEEDED(link->SetIconLocation(program.c_str(), 0))
            && SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&properties)))
            && SUCCEEDED(InitPropVariantFromString(wide(WindowsIntegration::appUserModelId).c_str(), &id))
            && SUCCEEDED(properties->SetValue(PKEY_AppUserModel_ID, id)) && SUCCEEDED(properties->Commit())
            && SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file)))
            && SUCCEEDED(file->Save(wide(path).c_str(), TRUE));
        PropVariantClear(&id);
        if (properties) properties->Release();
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
    return {QStringLiteral("Software"),
            QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation),
            QCoreApplication::applicationFilePath()};
}

QStringList WindowsIntegration::shellSuffixes() {
    auto suffixes = mediaSuffixes();
    // .ts is far more often TypeScript than an MPEG transport stream.
    suffixes.removeAll(QStringLiteral("ts"));
    return suffixes;
}

WindowsIntegration::WindowsIntegration(Locations locations) : where(std::move(locations)) {}

void WindowsIntegration::identifyProcess(bool dev) {
#ifdef Q_OS_WIN
    if (FAILED(SetCurrentProcessExplicitAppUserModelID(wide(dev ? "406labs.Player.Dev" : appUserModelId).c_str())))
        qWarning("Could not set Player's AppUserModelID");
#else
    Q_UNUSED(dev)
#endif
}

QString WindowsIntegration::shortcutAppUserModelId(const QString &path) {
    QString result;
#ifdef Q_OS_WIN
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellLinkW *link = nullptr;
    IPersistFile *file = nullptr;
    IPropertyStore *properties = nullptr;
    PROPVARIANT id;
    PropVariantInit(&id);
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))
            && SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file))) && SUCCEEDED(file->Load(wide(path).c_str(), STGM_READ))
            && SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&properties)))
            && SUCCEEDED(properties->GetValue(PKEY_AppUserModel_ID, &id)) && id.vt == VT_LPWSTR)
        result = QString::fromWCharArray(id.pwszVal);
    PropVariantClear(&id);
    if (properties) properties->Release();
    if (file) file->Release();
    if (link) link->Release();
    if (SUCCEEDED(apartment)) CoUninitialize();
#else
    Q_UNUSED(path);
#endif
    return result;
}

bool WindowsIntegration::supported() {
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

QString WindowsIntegration::applicationKey() const {
    return classes() + "\\Applications\\" + QFileInfo(where.executable).fileName();
}

QString WindowsIntegration::legacyApplicationKey() const {
    return classes() + "\\Applications\\player-qt.exe";
}

QString WindowsIntegration::progIdKey() const {
    return classes() + "\\" + legacyProgId;
}

QString WindowsIntegration::openWithKey(const QString &suffix) const {
    return classes() + "\\." + suffix + "\\OpenWithProgids";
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

std::optional<bool> WindowsIntegration::chosenFor(const QString &extension) {
#ifdef Q_OS_WIN
    // Windows 11 can retain an old UserChoice even after Settings changes the default.
    // Ask the shell to resolve the effective association for the signed-in user.
    wchar_t id[MAX_PATH];
    DWORD size = MAX_PATH;
    const auto result = AssocQueryStringW(ASSOCF_NOTRUNCATE, ASSOCSTR_PROGID,
        wide(extension).c_str(), nullptr, id, &size);
    if (result == HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION)
            || result == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)) return false;
    if (result != S_OK) return std::nullopt;
    const auto chosen = QString::fromWCharArray(id);
    return chosen.compare(legacyProgId, Qt::CaseInsensitive) == 0 ||
           chosen.compare(association(extension.mid(1)), Qt::CaseInsensitive) == 0;
#else
    Q_UNUSED(extension);
    return std::nullopt;
#endif
}

QString WindowsIntegration::settingsUrl() const {
#ifdef Q_OS_WIN
    // A per-user ProgID shadows the machine install, including for a portable copy.
    const auto key = progIdKey() + "\\shell\\open\\command";
    const auto root = readString(key).isEmpty() ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
    if (readString(key, {}, root).compare(command(), Qt::CaseInsensitive) != 0
            || readString(registeredApps(), "Player", root) != capabilities()) return {};
    for (const auto &extension : videoDefaults() + audioDefaults())
        if (readString(capabilities() + "\\FileAssociations", extension, root) != association(extension.mid(1))) return {};
    return root == HKEY_LOCAL_MACHINE ? "ms-settings:defaultapps?registeredAppMachine=Player"
                                      : "ms-settings:defaultapps?registeredAppUser=Player";
#else
    return {};
#endif
}

bool WindowsIntegration::remove() {
#ifdef Q_OS_WIN
    bool ok = deleteKey(applicationKey()) && deleteKey(legacyApplicationKey()) && deleteKey(progIdKey());
    ok = deleteKey(classes() + "\\" + videoProgId) && ok;
    ok = deleteKey(classes() + "\\" + audioProgId) && ok;
    ok = deleteKey(classes() + "\\CLSID\\" + thumbnailClass) && ok;
    if (readString(registeredApps(), "Player") == capabilities())
        ok = deleteValue(registeredApps(), "Player") && ok;
    ok = deleteKey(capabilities()) && ok;
    // Cover every suffix any version registered. Keep other apps' entries and defaults.
    for (const auto &suffix : mediaSuffixes()) {
        const auto key = openWithKey(suffix);
        ok = deleteValue(key, legacyProgId) && deleteValue(key, videoProgId) && deleteValue(key, audioProgId) &&
             deleteIfEmpty(key) && deleteIfEmpty(classes() + "\\." + suffix) && ok;
    }
    ok = (!QFile::exists(shortcut()) || QFile::remove(shortcut())) && ok;
    announce();
    return ok;
#else
    return true;
#endif
}

QList<WindowsIntegration::RegistryValue> WindowsIntegration::registryValues() const {
    const auto key = applicationKey(), legacy = progIdKey();
    const auto video = classes() + "\\" + videoProgId;
    const auto audio = classes() + "\\" + audioProgId;
    const auto server = classes() + "\\CLSID\\" + thumbnailClass + "\\InprocServer32";
    const auto dll = QFileInfo(where.executable).path() + "/player-audio-thumbnail.dll";
    const auto icon = "\"" + QDir::toNativeSeparators(where.executable) + "\",0";
    QList<RegistryValue> values{
        {key, "FriendlyAppName", "Player"},
        {key + "\\DefaultIcon", {}, icon},
        {key + "\\shell\\open\\command", {}, command()},
        {server, {}, QDir::toNativeSeparators(dll)},
        {server, "ThreadingModel", "Apartment"},
        // An upgrade cannot change UserChoice. Media still needs to handle MP3s
        // as well as videos. New Video choices keep Windows' own thumbnailer.
        {legacy + thumbnailSlot, {}, thumbnailClass},
        {audio + thumbnailSlot, {}, thumbnailClass},
        {capabilities(), "ApplicationName", "Player"},
        {capabilities(), "ApplicationDescription", "Play local video and audio files"},
        {capabilities(), "ApplicationIcon", icon}};
    for (const auto &id : {legacy, video, audio}) {
        values.append({id, {}, id == audio ? "Player audio file" : id == video ? "Player video file" : "Player media file"});
        values.append({id + "\\DefaultIcon", {}, icon});
        // Explorer composites the active ProgID's badge. Resource 1 is player.ico.
        values.append({id, "TypeOverlay", "\"" + QDir::toNativeSeparators(where.executable) + "\",-1"});
        values.append({id + "\\shell\\open", "FriendlyAppName", "Player"});
        values.append({id + "\\shell\\open\\command", {}, command()});
    }
    for (const auto &extension : videoDefaults() + audioDefaults())
        values.append({capabilities() + "\\FileAssociations", extension, association(extension.mid(1))});
    values.append({registeredApps(), "Player", capabilities()});
    for (const auto &suffix : shellSuffixes()) {
        values.append({key + "\\SupportedTypes", "." + suffix, {}});
        values.append({openWithKey(suffix), association(suffix), {}});
    }
    // Last, so a partial registration is retried on the next launch.
    values.append({key, "PlayerRevision", revision});
    return values;
}

bool WindowsIntegration::install() {
#ifdef Q_OS_WIN
    // Start clean so suffixes dropped in later versions do not linger.
    bool ok = remove();
    const auto values = registryValues();
    for (qsizetype i = 0; ok && i + 1 < values.size(); ++i)
        ok = writeString(values[i].key, values[i].name, values[i].data);
    ok = ok && QDir().mkpath(where.startMenu) && writeShortcut(shortcut(), where.executable)
        && writeString(values.last().key, values.last().name, values.last().data);
    if (!ok) {
        remove();
        qWarning("Could not add Player to the Start menu and Open with");
    }
    announce();
    return ok;
#else
    return false;
#endif
}

void WindowsIntegration::ensure() {
#ifdef Q_OS_WIN
    const auto key = applicationKey();
    const auto registeredCommand = readString(key + "\\shell\\open\\command");
    const auto current = registeredCommand.section('"', 1, 1);
    const bool thisCopy = current.compare(QDir::toNativeSeparators(where.executable), Qt::CaseInsensitive) == 0;
    if (installation(QFileInfo(where.executable).absolutePath(), userProgramsFolder()) != Installation::Portable) {
        if (!current.isEmpty() && !thisCopy && !QFileInfo(current).isFile()) remove();
        return;
    }
    // A portable launch must not mask a machine install or take over another current copy.
    if (current.isEmpty() && QFileInfo(readString(key + "\\shell\\open\\command", {}, HKEY_LOCAL_MACHINE)
            .section('"', 1, 1)).isFile()) return;
    // Revision 3 already has the current executable name and shortcut. Let that copy
    // add its own capabilities when it updates, even if a new ZIP runs first.
    if (!current.isEmpty() && !thisCopy && QFileInfo(current).isFile()
            && readString(key, "PlayerRevision").toInt() >= 3)
        return;
    if (thisCopy && registeredCommand == command() && readString(key, "PlayerRevision") == revision
            && !settingsUrl().isEmpty() && QFile::exists(shortcut()))
        return;
    install();
#endif
}
