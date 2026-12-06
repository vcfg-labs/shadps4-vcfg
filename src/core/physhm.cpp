// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <chrono>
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
#include "core/libraries/kernel/memory.h"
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

void CreatorLoop(std::filesystem::path dir, u64 size) {
    Common::SetCurrentThreadName("physhm_creator");
    u64 beat = 1;
    bool attached = false;
    const auto ready = dir / "physhm-d.ready";
    const auto cbeat = dir / "physhm-d.cbeat";
    while (true) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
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

    // The slot lies in the backing above the direct memory limit and below flexible memory,
    // so neither budget is charged.
    auto* memory = Core::Memory::Instance();
    const PAddr phys_base = ORBIS_KERNEL_TOTAL_MEM_DEV_PRO - PoolSlotSize;
    if (phys_base < memory->GetTotalDirectSize()) {
        LOG_ERROR(Core,
                  "physhm creator: slot {:#x} is inside direct memory (size {:#x}), no pool",
                  phys_base, memory->GetTotalDirectSize());
        return;
    }
    u8* backing = memory->GetAddressSpace().BackingBase() + phys_base;
    for (u64 page = 0; page < size / PoolPage; ++page) {
        *reinterpret_cast<u64*>(backing + page * PoolPage) = PoolPattern ^ page;
    }
    {
        std::scoped_lock lk{registry_mutex};
        registry.insert_or_assign(std::string{PoolName}, Object{phys_base, size});
    }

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
    std::thread(CreatorLoop, dir, size).detach();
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
