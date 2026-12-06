// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>
#include <string_view>

#include "common/types.h"

// Named physical shared memory objects (physhm, syscalls 629/630) for GoldHEN-style plugins.
// A built-in creator stands in for the console's external creator process: it carves one object
// out of the physical backing that lies outside both direct and flexible memory, so the game pays
// for none of it. Enabled by SHADPS4_GOLDHEN=1 together with SHADPS4_PHYSHM_POOL_MB.
namespace Core::Physhm {

struct Object {
    PAddr phys_base;
    u64 size;
};

// Starts the creator thread when the pool is requested by the environment. Call once, after
// the memory regions are set up and /data is mounted.
void StartCreator();

// Stops and joins the creator thread. Safe to call when it never started.
void StopCreator();

// True once StartCreator has registered the pool; syscalls 629/630 are served only then.
bool IsEnabled();

// Looks up a linked name. Returns nullopt when no object has that name.
std::optional<Object> Find(std::string_view name);

// Removes the name; existing descriptors and mappings stay valid. False when the name is unknown.
bool Unlink(std::string_view name);

} // namespace Core::Physhm
