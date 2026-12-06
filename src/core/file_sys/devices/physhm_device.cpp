// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "core/file_sys/devices/physhm_device.h"
#include "core/libraries/kernel/file_system.h"

namespace Core::Devices {

s32 PhyshmDevice::fstat(Libraries::Kernel::OrbisKernelStat* sb) {
    // As the console kernel reports a physhm descriptor: this mode, no links, the size in bytes
    // and in 16 KB pages as the block count.
    *sb = {};
    sb->st_mode = 0110666;
    sb->st_nlink = 0;
    sb->st_blksize = 0x4000;
    sb->st_size = static_cast<s64>(size);
    sb->st_blocks = static_cast<s64>(size / 0x4000);
    return ORBIS_OK;
}

s32 PhyshmDevice::ftruncate(s64) {
    // The object is created at its final size; resizing is not supported.
    return ORBIS_KERNEL_ERROR_EINVAL;
}

} // namespace Core::Devices
