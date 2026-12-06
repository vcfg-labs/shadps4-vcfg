// SPDX-FileCopyrightText: Copyright 2025 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <atomic>
#include <xxhash.h>
#include "common/logging/log.h"
#include "shader_recompiler/frontend/decode.h"
#include "video_core/amdgpu/regs_shader.h"

namespace AmdGpu {

Shader::ShaderParams GetParamsNoBinaryInfo(const u32* code, const UserData& user_data) {
    // Same window SearchBinaryInfo scans. Decode linearly and stop at the first s_endpgm
    // that no earlier forward branch jumps past, so shaders packed back to back are not merged.
    constexpr u32 search_limit = 0x4000;
    Shader::Gcn::GcnCodeSlice slice(code, code + search_limit);
    Shader::Gcn::GcnDecodeContext decoder;
    u32 pc = 0;
    u32 max_target = 0;
    u32 length = 0;
    while (pc + 8 <= search_limit * sizeof(u32)) {
        const auto inst = decoder.decodeInstruction(slice);
        if (inst.IsUnconditionalBranch() || inst.IsConditionalBranch()) {
            if (inst.opcode != Shader::Gcn::Opcode::S_SETPC_B64) {
                max_target = std::max(max_target, inst.BranchTarget(pc));
            }
        }
        pc += inst.length;
        if (inst.opcode == Shader::Gcn::Opcode::S_ENDPGM && max_target < pc) {
            length = pc;
            break;
        }
    }
    ASSERT_MSG(length != 0, "Shader binary info not found and no s_endpgm in {:#x} dwords",
               search_limit);
    const u64 hash = XXH3_64bits(code, length);
    // Called on every draw/dispatch, so only log the first few.
    static std::atomic<u32> num_logged{0};
    if (num_logged.fetch_add(1, std::memory_order_relaxed) < 16) {
        LOG_WARNING(Render,
                    "Shader at {:#x} has no binary info, using decoded length {:#x} hash {:#x}",
                    reinterpret_cast<uintptr_t>(code), length, hash);
    }
    return {
        .user_data = user_data,
        .code = std::span{code, length / sizeof(u32)},
        .hash = hash,
    };
}

} // namespace AmdGpu
