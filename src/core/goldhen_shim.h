// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// GoldHEN-style plugin support (custom modules with plugin_load), enabled by SHADPS4_GOLDHEN=1.
namespace Core::GoldHen {

bool IsEnabled();

// Traps GoldHEN SDK (500) and physhm (629/630) syscalls issued by guest code with SIGSYS.
void InstallSyscallFilter();

// Emulates a trapped syscall. Returns false if the signal is not ours.
bool HandleSigsys(void* siginfo, void* raw_context);

} // namespace Core::GoldHen
