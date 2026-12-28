#pragma once
#include <QCoreApplication>
#include <QDir>
#include <ggml-backend.h>
#include <string>

// On x86-64 Windows and Linux, ggml is built in several variants, one per level of processor
// instructions, and each engine keeps them in its own folder. Loading picks the fastest one this
// processor and system can run. Elsewhere the engine is built with its CPU code inside.
namespace CpuBackend {
// The folder the variants were looked for in, for an error message.
inline QString &searched() {
    static QString folder;
    return folder;
}

inline bool load(const char *engine) {
#ifdef PLAYER_GGML_VARIANTS
    const QString name = QString::fromLatin1(engine) + "-cpu";
    const QDir here(QCoreApplication::applicationDirPath());
    QStringList folders{here.filePath(name), here.filePath("../lib/player/" + name)};
    // Lets a test hide the variants, or offer only some of them.
    if (qEnvironmentVariableIsSet("PLAYER_GGML_CPU_DIR")) folders = {qEnvironmentVariable("PLAYER_GGML_CPU_DIR")};
    for (const auto &folder : folders) {
        if (!QDir(folder).exists()) continue;
        searched() = QDir::cleanPath(folder);
        ggml_backend_load_all_from_path(QDir::toNativeSeparators(searched()).toUtf8().constData());
        break;
    }
    if (searched().isEmpty()) searched() = QDir::cleanPath(folders.first());
#else
    (void)engine;
#endif
    return ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_CPU) != nullptr;
}

// The instructions the loaded CPU code uses, such as "SSE3 AVX AVX2 FMA".
inline std::string features() {
    const auto device = ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_CPU);
    if (!device) return {};
    const auto reg = ggml_backend_dev_backend_reg(device);
    using Features = ggml_backend_feature *(*)(ggml_backend_reg_t);
    const auto list = reinterpret_cast<Features>(ggml_backend_reg_get_proc_address(reg, "ggml_backend_get_features"));
    std::string names;
    for (auto *feature = list ? list(reg) : nullptr; feature && feature->name; ++feature) {
        if (std::string(feature->value) == "0") continue;
        if (!names.empty()) names += ' ';
        names += feature->name;
    }
    return names;
}
}
