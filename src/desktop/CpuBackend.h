#pragma once
#include <QCoreApplication>
#include "CpuFeatures.h"
#include <QDir>
#include <ggml-backend.h>
#ifndef PLAYER_GGML_VARIANTS
#include <ggml-cpu.h>
#endif
#include <string>

// On x86-64 Windows and Linux, ggml is built in several variants, one per level of processor
// instructions, and each engine keeps them in its own folder. Loading picks the fastest one this
// processor and system can run (CpuFeatures.h). Elsewhere the engine has its CPU code inside.
namespace CpuBackend {
// The folder the variants were looked for in, for an error message.
inline QString &searched() {
    static QString folder;
    return folder;
}

#ifdef PLAYER_GGML_VARIANTS
// Only the folders that ship with this helper, never one named by the environment, so unrelated
// code can't load and a broken install shows as one: the build folder, or on Linux an installed
// package's engines folder.
inline QStringList folders(const char *engine, const char *kind) {
    const QString name = QString::fromLatin1(engine) + '-' + QLatin1String(kind);
    const QDir here(QCoreApplication::applicationDirPath());
#ifdef Q_OS_WIN
    return {here.filePath(name)};
#else
    return {here.filePath(name), here.filePath("../lib/player/engines/" + name)};
#endif
}
#endif

inline bool load(const char *engine) {
#ifdef PLAYER_GGML_VARIANTS
    const auto folders = CpuBackend::folders(engine, "cpu");
#ifdef Q_OS_WIN
    const QString prefix = "ggml-cpu-", suffix = ".dll";
#else
    const QString prefix = "libggml-cpu-", suffix = ".so";
#endif
    searched() = QDir::cleanPath(folders.first());
    for (const auto &folder : folders) {
        const QDir dir(folder);
        if (!dir.exists()) continue;
        searched() = QDir::cleanPath(folder);
        QStringList present;
        for (const auto &file : dir.entryList({prefix + "*" + suffix}, QDir::Files))
            present << file.mid(prefix.size(), file.size() - prefix.size() - suffix.size());
        // The fastest variant this system runs. If its file won't load, the next one down.
        const unsigned have = CpuFeatures::detect();
        for (auto chosen = CpuFeatures::choose(present, have); !chosen.isEmpty();
             chosen = CpuFeatures::choose(present, have)) {
            const auto path = QDir::toNativeSeparators(dir.filePath(prefix + chosen + suffix));
            if (ggml_backend_load(path.toUtf8().constData())) break;
            present.removeAll(chosen);
        }
        break;
    }
    return ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_CPU) != nullptr;
#else
    // The CPU code is built in. Asking the registry would also start Metal on a Mac, which can
    // take half a minute, so leave that to the jobs that use it.
    (void)engine;
    return true;
#endif
}

// On Windows and Linux the GPU code is one more library, which needs the Vulkan driver. Without
// the driver, or a GPU it can use, it doesn't load and the jobs stay on the CPU. Only jobs call
// this, because finding the GPU can take a moment. Returns the GPU to use, or none.
inline ggml_backend_dev_t gpu(const char *engine) {
#ifdef PLAYER_GGML_VULKAN
#ifdef Q_OS_WIN
    const QString file = "ggml-vulkan.dll";
#else
    const QString file = "libggml-vulkan.so";
#endif
    for (const auto &folder : folders(engine, "gpu")) {
        const QDir dir(folder);
        if (!dir.exists(file)) continue;
        ggml_backend_load(QDir::toNativeSeparators(dir.filePath(file)).toUtf8().constData());
        break;
    }
#else
    (void)engine;
#endif
    // A dedicated card before the one built into the processor.
    if (const auto device = ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_GPU)) return device;
    return ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_IGPU);
}

// Where a device is among the GPUs, as whisper.cpp counts them in its gpu_device.
inline int gpuIndex(ggml_backend_dev_t device) {
    int index = 0;
    for (size_t i = 0; i < ggml_backend_dev_count(); ++i) {
        const auto each = ggml_backend_dev_get(i);
        if (each == device) return index;
        const auto type = ggml_backend_dev_type(each);
        if (type == GGML_BACKEND_DEVICE_TYPE_GPU || type == GGML_BACKEND_DEVICE_TYPE_IGPU) ++index;
    }
    return 0;
}

// For --version: "; GPU: " and the GPU the jobs would use, or none. Nothing where the GPU code is
// built in, because finding Metal on a Mac can take half a minute.
inline std::string gpuName(const char *engine) {
#ifdef PLAYER_GGML_VULKAN
    const auto device = gpu(engine);
    return std::string("; GPU: ") + (device ? ggml_backend_dev_description(device) : "none");
#else
    (void)engine;
    return {};
#endif
}

// The instructions the loaded CPU code uses, such as "SSE3 AVX AVX2 FMA".
inline std::string features() {
#ifdef PLAYER_GGML_VARIANTS
    const auto device = ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_CPU);
    if (!device) return {};
    const auto reg = ggml_backend_dev_backend_reg(device);
#else
    // Straight from the built-in CPU backend, without the registry and its other backends.
    const auto reg = ggml_backend_cpu_reg();
#endif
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
