// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>

#ifndef _WIN32
#include <dirent.h>
#include <strings.h>
#endif

#include "common/logging/log.h"
#include "common/singleton.h"
#include "common/va_ctx.h"
#include "core/file_sys/fs.h"
#include "core/libraries/libc_internal/libc_internal_io.h"
#include "core/libraries/libs.h"

// Minimal HLE of libc functions that GoldHEN-style plugins import. Pointers are host pointers
// (guest and host share one address space), so the host implementations are used directly.
namespace Libraries::LibcInternal {

char* PS4_SYSV_ABI internal_strncat(char* dest, const char* src, size_t n) {
    return std::strncat(dest, src, n);
}

const char* PS4_SYSV_ABI internal_strrchr(const char* str, int c) {
    return std::strrchr(str, c);
}

size_t PS4_SYSV_ABI internal_strnlen(const char* str, size_t maxlen) {
    return strnlen(str, maxlen);
}

s32 PS4_SYSV_ABI internal_strcasecmp(const char* a, const char* b) {
#ifdef _WIN32
    return _stricmp(a, b);
#else
    return strcasecmp(a, b);
#endif
}

size_t PS4_SYSV_ABI internal_strcspn(const char* str, const char* reject) {
    return std::strcspn(str, reject);
}

s32 PS4_SYSV_ABI internal_bcmp(const void* a, const void* b, size_t n) {
    return std::memcmp(a, b, n);
}

s32 PS4_SYSV_ABI internal_atoi(const char* str) {
    return std::atoi(str);
}

double PS4_SYSV_ABI internal_atof(const char* str) {
    return std::atof(str);
}

double PS4_SYSV_ABI internal_strtod(const char* str, char** end) {
    return std::strtod(str, end);
}

u64 PS4_SYSV_ABI internal_strtoul(const char* str, char** end, s32 base) {
    return std::strtoull(str, end, base);
}

void* PS4_SYSV_ABI internal_calloc(size_t n, size_t size) {
    return std::calloc(n, size);
}

// Host heap, like internal_malloc and internal_free.
void* PS4_SYSV_ABI internal_realloc(void* ptr, size_t size) {
    return std::realloc(ptr, size);
}

float PS4_SYSV_ABI internal_floorf(float x) {
    return std::floor(x);
}

float PS4_SYSV_ABI internal_roundf(float x) {
    return std::round(x);
}

float PS4_SYSV_ABI internal_fmodf(float x, float y) {
    return std::fmod(x, y);
}

float PS4_SYSV_ABI internal_log2f(float x) {
    return std::log2(x);
}

double PS4_SYSV_ABI internal_log2(double x) {
    return std::log2(x);
}

s64 PS4_SYSV_ABI internal_time(s64* out) {
    const s64 t = static_cast<s64>(std::time(nullptr));
    if (out) {
        *out = t;
    }
    return t;
}

// struct tm has the same layout on the guest (FreeBSD, with tm_gmtoff/tm_zone) and the host.
void* PS4_SYSV_ABI internal_localtime(const s64* t) {
    static thread_local std::tm result;
    const std::time_t tt = static_cast<std::time_t>(*t);
#ifdef _WIN32
    return localtime_s(&result, &tt) == 0 ? &result : nullptr;
#else
    return localtime_r(&tt, &result);
#endif
}

u64 PS4_SYSV_ABI internal_strftime(char* buf, size_t max, const char* fmt, const void* tm) {
    return std::strftime(buf, max, fmt, static_cast<const std::tm*>(tm));
}

s32 PS4_SYSV_ABI internal_fputc(s32 c, OrbisFILE* file) {
    const u8 ch = static_cast<u8>(c);
    return internal_fwrite(&ch, 1, 1, file) == 1 ? ch : -1;
}

s32 PS4_SYSV_ABI internal_ferror(OrbisFILE*) {
    return 0;
}

void PS4_SYSV_ABI internal_abort() {
    LOG_CRITICAL(Lib_LibcInternal, "guest called abort()");
    std::abort();
}

#ifndef _WIN32
// Guest-visible DIR: a host DIR plus the FreeBSD dirent that readdir returns
// (d_fileno u32, d_reclen u16, d_type u8, d_namlen u8, d_name[256]).
struct OrbisDirent {
    u32 d_fileno;
    u16 d_reclen;
    u8 d_type;
    u8 d_namlen;
    char d_name[256];
};

struct OrbisDir {
    DIR* host;
    OrbisDirent entry;
};

void* PS4_SYSV_ABI internal_opendir(const char* path) {
    auto* mnt = Common::Singleton<Core::FileSys::MntPoints>::Instance();
    bool ro = false;
    const auto host_path = mnt->GetHostPath(path, &ro);
    DIR* host = host_path.empty() ? nullptr : opendir(host_path.c_str());
    if (!host) {
        LOG_INFO(Lib_LibcInternal, "opendir {} -> {}: failed", path, host_path.string());
        return nullptr;
    }
    return new OrbisDir{host, {}};
}

void* PS4_SYSV_ABI internal_readdir(void* dir) {
    auto* d = static_cast<OrbisDir*>(dir);
    if (!d) {
        return nullptr;
    }
    const dirent* e = readdir(d->host);
    if (!e) {
        return nullptr;
    }
    std::memset(&d->entry, 0, sizeof(d->entry));
    d->entry.d_fileno = static_cast<u32>(e->d_ino);
    d->entry.d_reclen = sizeof(OrbisDirent);
    d->entry.d_type = e->d_type == DT_DIR ? 4 : (e->d_type == DT_REG ? 8 : 0);
    d->entry.d_namlen = static_cast<u8>(strnlen(e->d_name, sizeof(d->entry.d_name) - 1));
    std::memcpy(d->entry.d_name, e->d_name, d->entry.d_namlen);
    return &d->entry;
}

s32 PS4_SYSV_ABI internal_closedir(void* dir) {
    auto* d = static_cast<OrbisDir*>(dir);
    if (!d) {
        return -1;
    }
    closedir(d->host);
    delete d;
    return 0;
}
#else
void* PS4_SYSV_ABI internal_opendir(const char*) {
    return nullptr;
}
void* PS4_SYSV_ABI internal_readdir(void*) {
    return nullptr;
}
s32 PS4_SYSV_ABI internal_closedir(void*) {
    return -1;
}
#endif

void RegisterlibSceLibcInternalMisc(Core::Loader::SymbolsResolver* sym) {
#define LIBC_FN(nid, fn) LIB_FUNCTION(nid, "libSceLibcInternal", 1, "libSceLibcInternal", fn)
    LIBC_FN("kHg45qPC6f0", internal_strncat);
    LIBC_FN("9yDWMxEFdJU", internal_strrchr);
    LIBC_FN("5jNubw4vlAA", internal_strnlen);
    LIBC_FN("AV6ipCNa4Rw", internal_strcasecmp);
    LIBC_FN("q0F6yS-rCms", internal_strcspn);
    LIBC_FN("5TjaJwkLWxE", internal_bcmp);
    LIBC_FN("fPxypibz2MY", internal_atoi);
    LIBC_FN("SRI6S9B+-a4", internal_atof);
    LIBC_FN("2vDqwBlpF-o", internal_strtod);
    LIBC_FN("QxmSHBCuKTk", internal_strtoul);
    LIBC_FN("2X5agFjKxMc", internal_calloc);
    LIBC_FN("Y7aJ1uydPMo", internal_realloc);
    LIBC_FN("mKhVDmYciWA", internal_floorf);
    LIBC_FN("DDHG1a6+3q0", internal_roundf);
    LIBC_FN("88Vv-AzHVj8", internal_fmodf);
    LIBC_FN("hsi9drzHR2k", internal_log2f);
    LIBC_FN("Y5DhuDKGlnQ", internal_log2);
    LIBC_FN("wLlFkwG9UcQ", internal_time);
    LIBC_FN("efhK-YSUYYQ", internal_localtime);
    LIBC_FN("Av3zjWi64Kw", internal_strftime);
    LIBC_FN("aZK8lNei-Qw", internal_fputc);
    LIBC_FN("AHxyhN96dy4", internal_ferror);
    LIBC_FN("L1SBTkC+Cvw", internal_abort);
    LIBC_FN("ay3uROQAc5A", internal_opendir);
    LIBC_FN("lybyyKtP54c", internal_readdir);
    LIBC_FN("XepdqehVYe4", internal_closedir);
#undef LIBC_FN
}

} // namespace Libraries::LibcInternal
