// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <vector>
#include "common/types.h"
#include "core/module.h"

// GoldHEN-style plugin support (custom modules with plugin_load), enabled by SHADPS4_GOLDHEN=1.
namespace Core::GoldHen {

bool IsEnabled();

// HLE libraries (libkernel, VideoOut, GnmDriver, ...) have no Module, but GoldHEN plugins find
// them by name in the module list, and take their function addresses with sceKernelDlsym.
// They are reported as virtual modules with handles from VirtualModuleBase upwards.
constexpr s32 VirtualModuleBase = 0x1000;

// Handles of the virtual modules that are not already a loaded module (by name).
std::vector<s32> VirtualModuleHandles();
bool IsVirtualModule(s32 handle);
// False when the handle is no virtual module.
bool GetVirtualModuleInfo(s32 handle, OrbisKernelModuleInfo* info);
// Address of an HLE function (the shared patchable thunk) by name or NID. Null when unknown.
void* VirtualModuleDlsym(s32 handle, const char* symbol);
// The main module is named "eboot.bin" for plugins, as on a console.
void RenameMainModule(s32 handle, OrbisKernelModuleInfo* info);
void RenameMainModule(s32 handle, OrbisKernelModuleInfoEx* info);

// Traps GoldHEN SDK (500) and physhm (629/630) syscalls issued by guest code with SIGSYS.
void InstallSyscallFilter();

bool HandleSigsys(void* siginfo, void* raw_context);

} // namespace Core::GoldHen
