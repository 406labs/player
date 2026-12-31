#pragma once
#include <QString>
#include <QStringList>
#include <iterator>
#if defined(__x86_64__) || defined(_M_X64)
#define PLAYER_CPU_X86 1
#if defined(_MSC_VER)
#include <immintrin.h>
#include <intrin.h>
#else
#include <cpuid.h>
#endif
#endif
#ifdef __linux__
#include <sys/syscall.h>
#include <unistd.h>
#endif

// Which of ggml's x86-64 CPU variants a helper can run. ggml's own choice reads the processor's
// flags alone, so a system that doesn't save the wider registers, or a processor that reports AMX
// without its tiles, would get code that stops with an illegal instruction. This checks both.
namespace CpuFeatures {
enum Feature : unsigned {
    SSE42 = 1u << 0, AVX = 1u << 1, F16C = 1u << 2, FMA = 1u << 3, AVX2 = 1u << 4, BMI2 = 1u << 5,
    AVX_VNNI = 1u << 6, AVX512 = 1u << 7, AVX512_VBMI = 1u << 8, AVX512_VNNI = 1u << 9,
    AVX512_BF16 = 1u << 10, AMX = 1u << 11,
};
constexpr unsigned Haswell = SSE42 | AVX | F16C | FMA | AVX2 | BMI2;

struct Variant {
    const char *name;
    unsigned needs;
};
// The variants ggml builds with GGML_CPU_ALL_VARIANTS, and the instructions each one uses.
inline constexpr Variant variants[] = {
    {"x64", 0},
    {"sse42", SSE42},
    {"sandybridge", SSE42 | AVX},
    {"ivybridge", SSE42 | AVX | F16C},
    {"piledriver", SSE42 | AVX | F16C | FMA},
    {"haswell", Haswell},
    {"alderlake", Haswell | AVX_VNNI},
    {"skylakex", Haswell | AVX512},
    {"cannonlake", Haswell | AVX512 | AVX512_VBMI},
    {"cascadelake", Haswell | AVX512 | AVX512_VNNI},
    {"icelake", Haswell | AVX512 | AVX512_VBMI | AVX512_VNNI},
    {"cooperlake", Haswell | AVX512 | AVX512_VNNI | AVX512_BF16},
    {"zen4", Haswell | AVX512 | AVX512_VBMI | AVX512_VNNI | AVX512_BF16},
    {"sapphirerapids", Haswell | AVX512 | AVX512_VBMI | AVX512_VNNI | AVX512_BF16 | AMX},
};

// ggml's ranking: each instruction set outweighs all the ones before it.
inline int score(unsigned needs) {
    static constexpr unsigned order[] = {FMA, F16C, SSE42, BMI2, AVX, AVX2, AVX_VNNI, AVX512,
                                         AVX512_VBMI, AVX512_BF16, AVX512_VNNI, AMX};
    int total = 1;
    for (int i = 0; i < int(std::size(order)); ++i)
        if (needs & order[i]) total += 1 << i;
    return total;
}

// The fastest of the present variants whose every instruction this system can run, or an empty
// string when none can.
inline QString choose(const QStringList &present, unsigned have) {
    QString best;
    int bestScore = 0;
    for (const auto &variant : variants) {
        const auto name = QString::fromLatin1(variant.name);
        if (!present.contains(name) || (variant.needs & ~have)) continue;
        if (const int s = score(variant.needs); s > bestScore) {
            best = name;
            bestScore = s;
        }
    }
    return best;
}

// What the processor reports, and which register state the system saves and restores.
struct Cpuid {
    unsigned leaf1Ecx = 0, leaf7Ebx = 0, leaf7Ecx = 0, leaf7Edx = 0, leaf7Sub1Eax = 0;
    unsigned long long xcr0 = 0;
    bool tilesAllowed = false; // Linux hands out AMX tile state only on request.
};

inline unsigned features(const Cpuid &c) {
    const auto bit = [](unsigned value, int n) { return (value >> n) & 1u; };
    unsigned have = 0;
    if (bit(c.leaf1Ecx, 20)) have |= SSE42;
    if (bit(c.leaf7Ebx, 8)) have |= BMI2;
    // AVX, and the instructions that use its registers, need the system to save YMM state.
    const bool osxsave = bit(c.leaf1Ecx, 27);
    const bool ymm = osxsave && (c.xcr0 & 0x6) == 0x6;
    if (!ymm) return have;
    if (bit(c.leaf1Ecx, 28)) have |= AVX;
    if (bit(c.leaf1Ecx, 29)) have |= F16C;
    if (bit(c.leaf1Ecx, 12)) have |= FMA;
    if (bit(c.leaf7Ebx, 5)) have |= AVX2;
    if (bit(c.leaf7Sub1Eax, 4)) have |= AVX_VNNI;
    // AVX-512 needs the opmask and both halves of the ZMM registers saved too.
    const bool zmm = (c.xcr0 & 0xE0) == 0xE0;
    const bool avx512 = zmm && bit(c.leaf7Ebx, 16) && bit(c.leaf7Ebx, 17) && bit(c.leaf7Ebx, 28) &&
                        bit(c.leaf7Ebx, 30) && bit(c.leaf7Ebx, 31);
    if (avx512) {
        have |= AVX512;
        if (bit(c.leaf7Ecx, 1)) have |= AVX512_VBMI;
        if (bit(c.leaf7Ecx, 11)) have |= AVX512_VNNI;
        if (bit(c.leaf7Sub1Eax, 5)) have |= AVX512_BF16;
    }
    // AMX needs its tiles and int8 operations, tile state saved by the system, and permission.
    const bool tiles = (c.xcr0 & 0x60000) == 0x60000;
    if (avx512 && tiles && c.tilesAllowed && bit(c.leaf7Edx, 24) && bit(c.leaf7Edx, 25)) have |= AMX;
    return have;
}

inline Cpuid read() {
    Cpuid c;
#ifdef PLAYER_CPU_X86
    unsigned a = 0, b = 0, cx = 0, d = 0;
    const auto query = [&](unsigned leaf, unsigned sub) {
#if defined(_MSC_VER)
        int r[4];
        __cpuidex(r, int(leaf), int(sub));
        a = unsigned(r[0]), b = unsigned(r[1]), cx = unsigned(r[2]), d = unsigned(r[3]);
#else
        __cpuid_count(leaf, sub, a, b, cx, d);
#endif
    };
    query(0, 0);
    const unsigned highest = a;
    query(1, 0);
    c.leaf1Ecx = cx;
    if (highest >= 7) {
        query(7, 0);
        const unsigned subleaves = a;
        c.leaf7Ebx = b, c.leaf7Ecx = cx, c.leaf7Edx = d;
        if (subleaves >= 1) {
            query(7, 1);
            c.leaf7Sub1Eax = a;
        }
    }
    if ((c.leaf1Ecx >> 27) & 1u) {
#if defined(_MSC_VER)
        c.xcr0 = _xgetbv(0);
#else
        unsigned low = 0, high = 0;
        __asm__ volatile("xgetbv" : "=a"(low), "=d"(high) : "c"(0));
        c.xcr0 = (static_cast<unsigned long long>(high) << 32) | low;
#endif
    }
#ifdef __linux__
    // ARCH_REQ_XCOMP_PERM for XFEATURE_XTILEDATA. Granting it is what lets AMX code run at all.
    c.tilesAllowed = syscall(SYS_arch_prctl, 0x1023, 18) == 0;
#else
    c.tilesAllowed = true;
#endif
#endif
    return c;
}

inline unsigned detect() { return features(read()); }
}
