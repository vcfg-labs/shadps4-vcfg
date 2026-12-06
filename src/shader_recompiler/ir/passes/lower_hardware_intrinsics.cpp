// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <boost/container/small_vector.hpp>
#include "shader_recompiler/ir/ir_emitter.h"
#include "shader_recompiler/ir/program.h"

namespace Shader::Optimization {

static void LowerCmpClass(IR::Block& block, IR::Inst& inst) {
    ASSERT_MSG(inst.Arg(1).IsImmediate(), "Unable to resolve compare operation");
    const auto class_mask = static_cast<IR::FloatClassFunc>(inst.Arg(1).U32());
    if ((class_mask & IR::FloatClassFunc::NaN) == IR::FloatClassFunc::NaN) {
        inst.ReplaceOpcode(IR::Opcode::FPIsNan32);
    } else if ((class_mask & IR::FloatClassFunc::Infinity) == IR::FloatClassFunc::Infinity) {
        inst.ReplaceOpcode(IR::Opcode::FPIsInf32);
    } else if ((class_mask & IR::FloatClassFunc::Finite) == IR::FloatClassFunc::Finite) {
        IR::IREmitter ir{block, IR::Block::InstructionList::s_iterator_to(inst)};
        const IR::F32 value = IR::F32{inst.Arg(0)};
        inst.ReplaceUsesWithAndRemove(
            ir.LogicalNot(ir.LogicalOr(ir.FPIsNan(value), ir.FPIsInf(value))));
    } else {
        // Any other class combination: test the IEEE-754 bit pattern directly.
        IR::IREmitter ir{block, IR::Block::InstructionList::s_iterator_to(inst)};
        const IR::U32 bits = ir.BitCast<IR::U32>(IR::F32{inst.Arg(0)});
        const IR::U32 exp =
            ir.BitwiseAnd(ir.ShiftRightLogical(bits, ir.Imm32(23U)), ir.Imm32(0xFFU));
        const IR::U32 mant = ir.BitwiseAnd(bits, ir.Imm32(0x7FFFFFU));
        const IR::U1 neg = ir.INotEqual(ir.ShiftRightLogical(bits, ir.Imm32(31U)), ir.Imm32(0U));
        const IR::U1 exp_max = ir.IEqual(exp, ir.Imm32(0xFFU));
        const IR::U1 exp_zero = ir.IEqual(exp, ir.Imm32(0U));
        const IR::U1 mant_zero = ir.IEqual(mant, ir.Imm32(0U));
        const IR::U1 quiet = ir.INotEqual(ir.BitwiseAnd(mant, ir.Imm32(0x400000U)), ir.Imm32(0U));
        const IR::U1 nan = ir.LogicalAnd(exp_max, ir.LogicalNot(mant_zero));
        const IR::U1 inf = ir.LogicalAnd(exp_max, mant_zero);
        const IR::U1 zero = ir.LogicalAnd(exp_zero, mant_zero);
        const IR::U1 denorm = ir.LogicalAnd(exp_zero, ir.LogicalNot(mant_zero));
        const IR::U1 normal = ir.LogicalNot(ir.LogicalOr(exp_zero, exp_max));
        const IR::U1 pos = ir.LogicalNot(neg);
        const std::pair<IR::FloatClassFunc, IR::U1> classes[] = {
            {IR::FloatClassFunc::SignalingNan, ir.LogicalAnd(nan, ir.LogicalNot(quiet))},
            {IR::FloatClassFunc::QuietNan, ir.LogicalAnd(nan, quiet)},
            {IR::FloatClassFunc::NegativeInfinity, ir.LogicalAnd(inf, neg)},
            {IR::FloatClassFunc::NegativeNormal, ir.LogicalAnd(normal, neg)},
            {IR::FloatClassFunc::NegativeDenorm, ir.LogicalAnd(denorm, neg)},
            {IR::FloatClassFunc::NegativeZero, ir.LogicalAnd(zero, neg)},
            {IR::FloatClassFunc::PositiveZero, ir.LogicalAnd(zero, pos)},
            {IR::FloatClassFunc::PositiveDenorm, ir.LogicalAnd(denorm, pos)},
            {IR::FloatClassFunc::PositiveNormal, ir.LogicalAnd(normal, pos)},
            {IR::FloatClassFunc::PositiveInfinity, ir.LogicalAnd(inf, pos)},
        };
        IR::U1 result = ir.Imm1(false);
        for (const auto& [flag, test] : classes) {
            if ((class_mask & flag) == flag) {
                result = ir.LogicalOr(result, test);
            }
        }
        inst.ReplaceUsesWithAndRemove(result);
    }
}

static void LowerPackedAncillary(IR::Inst& value) {
    boost::container::small_vector<IR::Inst*, 4> extracts;
    for (const auto& [user, operand] : value.Uses()) {
        if (user->GetOpcode() == IR::Opcode::BitFieldUExtract && operand == 0 &&
            user->Arg(1).IsImmediate() && user->Arg(2).IsImmediate()) {
            extracts.push_back(user);
        }
    }
    for (IR::Inst* const inst : extracts) {
        const u32 offset = inst->Arg(1).U32();
        const u32 bits = inst->Arg(2).U32();
        IR::IREmitter ir{*inst->GetParent(), IR::Block::InstructionList::s_iterator_to(*inst)};
        if (offset >= 8 && offset + bits <= 12) {
            const auto sample_index = ir.GetAttributeU32(IR::Attribute::SampleIndex);
            if (offset == 8 && bits == 4) {
                inst->ReplaceUsesWithAndRemove(sample_index);
            } else {
                inst->ReplaceUsesWithAndRemove(
                    ir.BitFieldExtract(sample_index, ir.Imm32(offset - 8), ir.Imm32(bits)));
            }
        } else if (offset >= 16 && offset + bits <= 27) {
            const auto mrt_index = ir.GetAttributeU32(IR::Attribute::RenderTargetIndex);
            if (offset == 16 && bits == 11) {
                inst->ReplaceUsesWithAndRemove(mrt_index);
            } else {
                inst->ReplaceUsesWithAndRemove(
                    ir.BitFieldExtract(mrt_index, ir.Imm32(offset - 16), ir.Imm32(bits)));
            }
        } else {
            UNREACHABLE_MSG("Unhandled bitfield extract from ancillary VGPR offset={}, bits={}",
                            offset, bits);
        }
    }
    value.ReplaceUsesWithAndRemove(IR::Value{0U});
}

static void LowerMaskedBitCount(IR::Block& block, IR::Inst& inst) {
    IR::IREmitter ir{block, IR::Block::InstructionList::s_iterator_to(inst)};
    const IR::U32 thread_mask{
        ir.GetAttributeU32(IR::Attribute::SubgroupLtMask, inst.Arg(2).U1() ? 1 : 0)};
    const IR::U32 masked_value{ir.BitCount(ir.BitwiseAnd(IR::U32{inst.Arg(0)}, thread_mask))};
    inst.ReplaceUsesWithAndRemove(ir.IAdd(masked_value, IR::U32{inst.Arg(1)}));
}

static void Lower(IR::Block& block, IR::Inst& inst) {
    switch (inst.GetOpcode()) {
    case IR::Opcode::FPCmpClass32:
        return LowerCmpClass(block, inst);
    case IR::Opcode::GetAttributeU32:
        if (inst.Arg(0).Attribute() == IR::Attribute::PackedAncillary) {
            LowerPackedAncillary(inst);
        }
        break;
    case IR::Opcode::MaskedBitCount32:
        return LowerMaskedBitCount(block, inst);
    default:
        break;
    }
}

void LowerHardwareIntrinsics(IR::Program& program) {
    for (IR::Block* const block : program.blocks) {
        for (IR::Inst& inst : block->Instructions()) {
            Lower(*block, inst);
        }
    }
}

} // namespace Shader::Optimization
