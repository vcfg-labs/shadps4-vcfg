// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "common/types.h"

namespace Core::HleThunks {

// Returns a guest-visible thunk that jumps to the HLE host function at host_addr.
// One 32-byte slot per host address, so all aliases share it. Returns host_addr on failure.
VAddr Get(VAddr host_addr);

} // namespace Core::HleThunks
