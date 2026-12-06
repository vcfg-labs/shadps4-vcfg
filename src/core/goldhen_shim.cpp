// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstdlib>
#include <cstring>

#include "core/goldhen_shim.h"

namespace Core::GoldHen {

bool IsEnabled() {
    static const bool enabled = [] {
        const char* env = std::getenv("SHADPS4_GOLDHEN");
        return env && std::strcmp(env, "1") == 0;
    }();
    return enabled;
}

} // namespace Core::GoldHen
