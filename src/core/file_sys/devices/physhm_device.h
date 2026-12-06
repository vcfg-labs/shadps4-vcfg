// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "core/file_sys/devices/base_device.h"

namespace Core::Devices {

// A descriptor of a physhm object (syscall 629). It is only mapped; reads and writes go
// through the mapping, as on the console.
class PhyshmDevice final : public BaseDevice {
public:
    PhyshmDevice(PAddr phys_base, u64 size) : phys_base{phys_base}, size{size} {}
    ~PhyshmDevice() override = default;

    PAddr PhysBase() const {
        return phys_base;
    }

    u64 Size() const {
        return size;
    }

    s32 fstat(Libraries::Kernel::OrbisKernelStat* sb) override;
    s32 ftruncate(s64 length) override;

private:
    PAddr phys_base;
    u64 size;
};

} // namespace Core::Devices
