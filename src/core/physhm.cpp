// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>

#include <fmt/format.h>

#include "common/logging/log.h"
#include "common/singleton.h"
#include "common/thread.h"
#include "core/file_sys/fs.h"
#include "core/goldhen_shim.h"
#include "core/memory.h"
#include "core/physhm.h"

#ifdef __linux__
#include <unistd.h>
#endif

namespace Core::Physhm {

namespace {

// The creator protocol of the vcfg plugin's netpool service: object name, page pattern and the
// marker files in /data/bb_probe.
constexpr std::string_view PoolName = "/vcfg-phd";
constexpr u64 PoolPattern = 0x5643464750484431ULL; // "VCFGPHD1" ^ page index
constexpr u64 PoolPage = 0x4000;
constexpr u64 PoolSlotSize = 64_MB;
constexpr std::string_view MarkerDir = "/data/bb_probe";

std::mutex registry_mutex;
std::map<std::string, Object, std::less<>> registry;
std::atomic<bool> enabled{false};
std::jthread creator_thread;

void WriteMarker(const std::filesystem::path& path, const std::string& text) {
    // Write and rename, so the guest never reads half a file.
    auto tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << text;
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        LOG_WARNING(Core, "physhm creator: cannot write {}: {}", path.string(), ec.message());
    }
}

std::string ReadMarker(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::string line;
    std::getline(in, line);
    return line;
}

void CreatorLoop(std::stop_token stop, std::filesystem::path dir, u64 size) {
    Common::SetCurrentThreadName("physhm_creator");
    u64 beat = 1;
    bool attached = false;
    const auto ready = dir / "physhm-d.ready";
    const auto cbeat = dir / "physhm-d.cbeat";
    std::mutex wait_mutex;
    std::condition_variable_any wait_cv;
    while (true) {
        {
            std::unique_lock lk{wait_mutex};
            wait_cv.wait_for(lk, stop, std::chrono::seconds(1), [] { return false; });
        }
        if (stop.stop_requested()) {
            return;
        }
        WriteMarker(cbeat, fmt::format("beat {}\n", ++beat));
        std::error_code ec;
        if (!attached && std::filesystem::exists(dir / "physhm-d.attached", ec)) {
            attached = true;
            LOG_INFO(Core, "physhm creator: {} attached by the game ({} MB), held until exit",
                     PoolName, size >> 20);
        }
        if (std::filesystem::exists(dir / "physhm-d.done", ec)) {
            LOG_INFO(Core, "physhm creator: done marker \"{}\": leaving, the name is removed",
                     ReadMarker(dir / "physhm-d.done"));
            Unlink(PoolName);
            std::filesystem::remove(ready, ec);
            std::filesystem::remove(cbeat, ec);
            return;
        }
    }
}

} // Anonymous namespace

void StartCreator() {
    if (!GoldHen::IsEnabled()) {
        return;
    }
    const char* env = std::getenv("SHADPS4_PHYSHM_POOL_MB");
    if (env == nullptr || *env == '\0') {
        return;
    }
    const int mb = std::atoi(env);
    if (mb != 4 && mb != 8 && mb != 16 && mb != 24 && mb != 32) {
        LOG_ERROR(Core, "physhm creator: SHADPS4_PHYSHM_POOL_MB={} is not 4/8/16/24/32, no pool",
                  env);
        return;
    }
    const u64 size = static_cast<u64>(mb) * 1_MB;

    // The slot is the top PoolSlotSize of the gap between direct memory [0, direct_top) and
    // flexible memory [flex_base, flex_base + flex_size) in the backing, so it overlaps neither
    // and neither budget is charged.
    auto* memory = Core::Memory::Instance();
    const u64 direct_top = memory->GetTotalDirectSize();
    const PAddr flex_base = memory->GetFlexiblePhysBase();
    const u64 flex_size = memory->GetTotalFlexibleSize();
    if (flex_base < PoolSlotSize || flex_base - PoolSlotSize < direct_top) {
        LOG_ERROR(Core,
                  "physhm creator: no {} MB gap between direct [0, {:#x}) and flexible [{:#x}, "
                  "{:#x}), no pool",
                  PoolSlotSize >> 20, direct_top, flex_base, flex_base + flex_size);
        return;
    }
    const PAddr phys_base = flex_base - PoolSlotSize;
    LOG_INFO(Core,
             "physhm creator: pool [{:#x}, {:#x}) vs direct [0, {:#x}) and flexible [{:#x}, "
             "{:#x}): no overlap",
             phys_base, phys_base + size, direct_top, flex_base, flex_base + flex_size);
    u8* backing = memory->GetAddressSpace().BackingBase() + phys_base;
    for (u64 page = 0; page < size / PoolPage; ++page) {
        *reinterpret_cast<u64*>(backing + page * PoolPage) = PoolPattern ^ page;
    }
    {
        std::scoped_lock lk{registry_mutex};
        registry.insert_or_assign(std::string{PoolName}, Object{phys_base, size});
    }
    enabled = true;

    auto* mnt = Common::Singleton<Core::FileSys::MntPoints>::Instance();
    const auto dir = mnt->GetHostPath(MarkerDir);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    for (const char* stale : {"physhm-d.ready", "physhm-d.cbeat", "physhm-d.attached",
                              "physhm-d.alive", "physhm-d.done"}) {
        std::filesystem::remove(dir / stale, ec);
    }
#ifdef __linux__
    const int pid = getpid();
#else
    const int pid = 0;
#endif
    WriteMarker(dir / "physhm-d.cbeat", "beat 1\n");
    WriteMarker(dir / "physhm-d.ready",
                fmt::format("vcfg-phd 1\nname {}\nsize {}\npid {}\nmode keep\n", PoolName, size,
                            pid));
    LOG_INFO(Core, "physhm creator: {} {} MB at phys {:#x}, ready file written in {}", PoolName,
             mb, phys_base, dir.string());
    creator_thread = std::jthread(CreatorLoop, dir, size);
}

void StopCreator() {
    if (creator_thread.joinable()) {
        creator_thread.request_stop();
        creator_thread.join();
    }
}

bool IsEnabled() {
    return enabled;
}

std::optional<Object> Find(std::string_view name) {
    std::scoped_lock lk{registry_mutex};
    const auto it = registry.find(name);
    if (it == registry.end()) {
        return std::nullopt;
    }
    return it->second;
}

bool Unlink(std::string_view name) {
    std::scoped_lock lk{registry_mutex};
    const auto it = registry.find(name);
    if (it == registry.end()) {
        return false;
    }
    registry.erase(it);
    return true;
}

} // namespace Core::Physhm
