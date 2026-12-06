// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstring>
#include <mutex>
#include <unordered_map>

#include "common/logging/log.h"
#include "core/hle_thunks.h"
#include "core/memory.h"

namespace Core::HleThunks {

namespace {

// Below GameModuleLoadBase (module.cpp), so hooks in custom modules can reach slots with rel32.
constexpr VAddr RegionHint = 0x7F000000;
constexpr u64 RegionSize = 256_KB;
constexpr u64 SlotSize = 32;

std::mutex mutex;
std::unordered_map<VAddr, VAddr> thunks;
u8* region = nullptr;
u64 used = 0;
bool failed = false;

bool MapRegion() {
    void* addr = reinterpret_cast<void*>(RegionHint);
    const s32 result = Memory::Instance()->MapMemory(
        &addr, RegionHint, RegionSize, MemoryProt::CpuReadWrite | MemoryProt::CpuExec,
        MemoryMapFlags::NoFlags, VMAType::Code, "HLE thunks");
    if (result != 0) {
        LOG_ERROR(Core_Linker, "HLE thunks: mapping failed: {:#x}", result);
        return false;
    }
    region = static_cast<u8*>(addr);
    std::memset(region, 0xCC, RegionSize);
    LOG_INFO(Core_Linker, "HLE thunks: region {:#x} size {:#x}", reinterpret_cast<VAddr>(region),
             RegionSize);
    return true;
}

} // Anonymous namespace

VAddr Get(VAddr host_addr) {
    std::scoped_lock lk{mutex};
    if (const auto it = thunks.find(host_addr); it != thunks.end()) {
        return it->second;
    }
    if (!region && !failed && !MapRegion()) {
        failed = true;
    }
    if (failed) {
        return host_addr;
    }
    if (used + SlotSize > RegionSize) {
        LOG_ERROR(Core_Linker, "HLE thunks: region full, using host address");
        failed = true;
        return host_addr;
    }
    u8* slot = region + used;
    used += SlotSize;
    // movabs r11, imm64; jmp r11; then 0xCC padding (already filled).
    slot[0] = 0x49;
    slot[1] = 0xBB;
    std::memcpy(slot + 2, &host_addr, sizeof(host_addr));
    slot[10] = 0x41;
    slot[11] = 0xFF;
    slot[12] = 0xE3;
    const VAddr thunk = reinterpret_cast<VAddr>(slot);
    thunks.emplace(host_addr, thunk);
    return thunk;
}

} // namespace Core::HleThunks
