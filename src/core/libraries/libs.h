// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "core/loader/elf.h"
#include "core/loader/symbols_resolver.h"
#include "core/tls.h"

void LinkSymbolImpl(Core::Loader::SymbolsResolver* sym, char const* nid, char const* lib,
                    u16 libversion, char const* mod, u64 symbol, Core::Loader::SymbolType sym_type);

#define LIB_FUNCTION(nid, lib, libversion, mod, function)                                          \
    LinkSymbolImpl(sym, nid, lib, libversion, mod, reinterpret_cast<u64>(HOST_CALL(function)),     \
                   Core::Loader::SymbolType::Function)

// Variadic HLE functions (declared with VA_ARGS / VA_CTX from common/va_ctx.h) must be linked
// directly, without the HOST_CALL wrapper. VA_CTX takes &overflow_arg_area, which is only the
// guest's stack-argument area if the function is entered straight from the guest call. Through
// the wrapper it points into the wrapper's own frame, where the compiler copies only the first
// stack argument, so the 2nd and later stack varargs are read from garbage.
#define LIB_FUNCTION_VA(nid, lib, libversion, mod, function)                                       \
    LinkSymbolImpl(sym, nid, lib, libversion, mod, reinterpret_cast<u64>(function),                \
                   Core::Loader::SymbolType::Function)

#define LIB_OBJ(nid, lib, libversion, mod, obj)                                                    \
    LinkSymbolImpl(sym, nid, lib, libversion, mod, reinterpret_cast<u64>(obj),                     \
                   Core::Loader::SymbolType::Object)

namespace Libraries {

void InitHLELibs(Core::Loader::SymbolsResolver* sym);

} // namespace Libraries
