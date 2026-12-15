// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <regex>
#include <string>
#include <utility>
#include <vector>

#include "common/elf_info.h"
#include "common/logging/log.h"
#include "common/singleton.h"
#include "core/file_sys/devices/physhm_device.h"
#include "core/file_sys/fs.h"
#include "core/goldhen_shim.h"
#include "core/hle_thunks.h"
#include "core/linker.h"
#include "core/physhm.h"

#ifdef __linux__
#include <csignal>
#include <cstddef>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/ucontext.h>
#include <unistd.h>
#endif

namespace Core::GoldHen {

bool IsEnabled() {
    static const bool enabled = [] {
        const char* env = std::getenv("SHADPS4_GOLDHEN");
        return env && std::strcmp(env, "1") == 0;
    }();
    return enabled;
}

namespace {

struct VirtualModule {
    const char* name;           // as a console module list names it
    const char* library_prefix; // HLE library names that belong to it
    const char* library_prefix2;
};

constexpr VirtualModule VirtualModules[] = {
    {"libkernel.sprx", "libkernel", "libScePosix"},
    {"libSceLibcInternal.sprx", "libSceLibcInternal", "libc"},
    {"libSceVideoOut.sprx", "libSceVideoOut", nullptr},
    {"libSceGnmDriver.sprx", "libSceGnmDriver", nullptr},
    {"libScePad.sprx", "libScePad", nullptr},
    {"libSceUserService.sprx", "libSceUserService", nullptr},
};
constexpr size_t VirtualModuleCount = std::size(VirtualModules);

bool HasLoadedModule(std::string_view name) {
    auto* linker = Common::Singleton<Core::Linker>::Instance();
    for (s32 i = 0; auto* module = linker->GetModule(i); i++) {
        if (std::string_view{module->info.name.data()} == name) {
            return true;
        }
    }
    return false;
}

} // Anonymous namespace

std::vector<s32> VirtualModuleHandles() {
    std::vector<s32> handles;
    for (size_t i = 0; i < VirtualModuleCount; i++) {
        if (!HasLoadedModule(VirtualModules[i].name)) {
            handles.push_back(VirtualModuleBase + static_cast<s32>(i));
        }
    }
    return handles;
}

bool IsVirtualModule(s32 handle) {
    return handle >= VirtualModuleBase &&
           handle < VirtualModuleBase + static_cast<s32>(VirtualModuleCount);
}

bool GetVirtualModuleInfo(s32 handle, OrbisKernelModuleInfo* info) {
    if (!IsVirtualModule(handle)) {
        return false;
    }
    const auto& vm = VirtualModules[handle - VirtualModuleBase];
    *info = OrbisKernelModuleInfo{};
    std::strncpy(info->name.data(), vm.name, info->name.size() - 1);
    info->num_segments = 0;
    return true;
}

void* VirtualModuleDlsym(s32 handle, const char* symbol) {
    if (!IsVirtualModule(handle) || !symbol) {
        return nullptr;
    }
    const auto& vm = VirtualModules[handle - VirtualModuleBase];
    const std::string nid = StringToNid(symbol);
    auto* linker = Common::Singleton<Core::Linker>::Instance();
    for (const auto& record : linker->GetHLESymbols().GetSymbols()) {
        const auto& s = record.symbol;
        if (s.type != Loader::SymbolType::Function || (s.name != nid && s.name != symbol)) {
            continue;
        }
        if (!s.library.starts_with(vm.library_prefix) &&
            !(vm.library_prefix2 && s.library.starts_with(vm.library_prefix2))) {
            continue;
        }
        return reinterpret_cast<void*>(HleThunks::Get(record.virtual_address));
    }
    return nullptr;
}

void RenameMainModule(s32 handle, OrbisKernelModuleInfo* info) {
    if (handle == 0) {
        info->name.fill('\0');
        std::strcpy(info->name.data(), "eboot.bin");
    }
}

void RenameMainModule(s32 handle, OrbisKernelModuleInfoEx* info) {
    if (handle == 0) {
        info->name.fill('\0');
        std::strcpy(info->name.data(), "eboot.bin");
    }
}

#ifdef __linux__

namespace {

constexpr u32 SysGoldHenSdk = 500;
constexpr u32 SysPhyshmOpen = 629;
constexpr u32 SysPhyshmUnlink = 630;

// Guest code lives below the shadPS4 executable (see USER_MAX in address_space.cpp).
constexpr u32 GuestIpHighLimit = 0x5500;

// si_code of a seccomp SECCOMP_RET_TRAP signal (SYS_SECCOMP, not always exposed by libc headers).
constexpr int SiCodeSeccomp = 1;

constexpr u64 GoldHenSdkVersion = 0x100;
constexpr u64 OrbisEperm = 1;
constexpr u64 OrbisEnoent = 2;
constexpr u64 OrbisEfault = 14;
constexpr u64 OrbisEinval = 22;
constexpr u64 OrbisEnametoolong = 63;
constexpr u64 OrbisEnosys = 78;
constexpr u64 OrbisOCreat = 0x200;
constexpr size_t PhyshmNameMax = 256;

enum SdkCmd : u64 {
    Version = 0,
    Klog = 1,
    Jailbreak = 2,
    Unjailbreak = 3,
    ProcessInfo = 4,
    ProcessRw = 5,
    ProcessPrxLoad = 6,
    ProcessPrxUnload = 7,
};

#pragma pack(push, 1)
struct ProcInfo {
    s32 pid;
    char name[40];
    char path[64];
    char titleid[16];
    char contentid[64];
    char version[6];
    u64 base_address;
};
struct ProcRw {
    u64 address;
    void* data;
    u64 length;
    u64 write_flags;
};
struct ProcPrxLoad {
    char process_name[32];
    char prx_path[100];
    u64 res;
};
struct ProcPrxUnload {
    char process_name[32];
    u64 prx_handle;
    u64 res;
};
#pragma pack(pop)
static_assert(sizeof(ProcInfo) == 202);

bool IsCusaId(std::string_view id) {
    static const std::regex cusa{"CUSA[0-9]{5}"};
    return std::regex_match(id.begin(), id.end(), cusa);
}

std::string TitleId() {
    if (const char* env = std::getenv("SHADPS4_GOLDHEN_TITLE_ID"); env && IsCusaId(env)) {
        return env;
    }
    const auto serial = Common::ElfInfo::Instance().GameSerial();
    if (IsCusaId(serial)) {
        return std::string{serial};
    }
    return "CUSA00000";
}

template <size_t N>
void CopyString(char (&dst)[N], std::string_view src) {
    const size_t len = std::min(src.size(), N - 1);
    std::memcpy(dst, src.data(), len);
    dst[len] = '\0';
}

// Built once when the filter is installed: the SIGSYS handler must not allocate or take locks.
ProcInfo g_proc_info_template;

void BuildProcInfoTemplate() {
    ProcInfo& info = g_proc_info_template;
    std::memset(&info, 0, sizeof(info));
    const std::string title_id = TitleId();
    CopyString(info.name, "eboot.bin");
    CopyString(info.path, "/app0/eboot.bin");
    CopyString(info.titleid, title_id);
    CopyString(info.contentid, "UP0000-" + title_id + "_00-0000000000000000");
    const auto app_ver = Common::ElfInfo::Instance().AppVer();
    CopyString(info.version, app_ver.size() == 5 ? app_ver : std::string_view{"01.00"});
}

void FillProcInfo(ProcInfo* info) {
    *info = g_proc_info_template;
    info->pid = getpid();
    if (auto* module = Common::Singleton<Core::Linker>::Instance()->GetModule(0)) {
        info->base_address = module->GetBaseAddress();
    }
}

std::pair<u64, bool> HandleSdkCmd(u64 cmd, void* data) {
    switch (cmd) {
    case SdkCmd::Version:
        return {GoldHenSdkVersion, false};
    case SdkCmd::Klog:
        if (data) {
            LOG_INFO(Core, "GoldHEN klog: {}", static_cast<const char*>(data));
        }
        return {0, false};
    case SdkCmd::Jailbreak:
    case SdkCmd::Unjailbreak:
        return {0, false};
    case SdkCmd::ProcessInfo: {
        if (!data) {
            return {OrbisEinval, true};
        }
        auto* info = static_cast<ProcInfo*>(data);
        FillProcInfo(info);
        LOG_INFO(Core, "GoldHEN proc_info: titleid {} base {:#x}", info->titleid,
                 info->base_address);
        return {0, false};
    }
    case SdkCmd::ProcessRw: {
        auto* rw = static_cast<ProcRw*>(data);
        if (!rw) {
            return {OrbisEinval, true};
        }
        auto* target = reinterpret_cast<void*>(rw->address);
        if (rw->write_flags) {
            std::memcpy(target, rw->data, rw->length);
        } else {
            std::memcpy(rw->data, target, rw->length);
        }
        return {0, false};
    }
    case SdkCmd::ProcessPrxLoad:
        if (data) {
            static_cast<ProcPrxLoad*>(data)->res = static_cast<u64>(-1);
        }
        return {0, false};
    case SdkCmd::ProcessPrxUnload:
        if (data) {
            static_cast<ProcPrxUnload*>(data)->res = static_cast<u64>(-1);
        }
        return {0, false};
    default:
        LOG_WARNING(Core, "GoldHEN sdk cmd {} unsupported", cmd);
        return {OrbisEinval, true};
    }
}

// Reads a NUL-terminated guest string. Guest code is trapped synchronously, so its memory is
// mapped and no emulator lock is held here.
bool ReadGuestName(u64 addr, std::string& out, u64& err) {
    if (addr == 0) {
        err = OrbisEfault;
        return false;
    }
    const char* p = reinterpret_cast<const char*>(addr);
    const size_t len = strnlen(p, PhyshmNameMax);
    if (len == PhyshmNameMax) {
        err = OrbisEnametoolong;
        return false;
    }
    out.assign(p, len);
    return true;
}

// physhm_open(name, flags, mode): opens a linked object as a new descriptor.
std::pair<u64, bool> HandlePhyshmOpen(u64 name_addr, u64 flags, u64 mode) {
    std::string name;
    u64 err = 0;
    if (!ReadGuestName(name_addr, name, err)) {
        return {err, true};
    }
    if (flags & OrbisOCreat) {
        LOG_INFO(Core, "GoldHEN: physhm_open {} flags {:#x}: create refused (EPERM)", name, flags);
        return {OrbisEperm, true};
    }
    const auto object = Core::Physhm::Find(name);
    if (!object) {
        LOG_INFO(Core, "GoldHEN: physhm_open {} flags {:#x}: no such object (ENOENT)", name, flags);
        return {OrbisEnoent, true};
    }
    auto* h = Common::Singleton<Core::FileSys::HandleTable>::Instance();
    const int fd = h->CreateHandle();
    auto* file = h->GetFile(fd);
    file->type = Core::FileSys::FileType::Device;
    file->m_guest_name = name;
    file->device = std::make_shared<Core::Devices::PhyshmDevice>(object->phys_base, object->size);
    file->is_opened = true;
    LOG_INFO(Core, "GoldHEN: physhm_open {} flags {:#x} mode {:#o} -> fd {} ({:#x} bytes)", name,
             flags, mode, fd, object->size);
    return {static_cast<u64>(fd), false};
}

std::pair<u64, bool> HandlePhyshmUnlink(u64 name_addr) {
    std::string name;
    u64 err = 0;
    if (!ReadGuestName(name_addr, name, err)) {
        return {err, true};
    }
    const bool removed = Core::Physhm::Unlink(name);
    LOG_INFO(Core, "GoldHEN: physhm_unlink {} -> {}", name, removed ? "removed" : "ENOENT");
    return removed ? std::pair<u64, bool>{0, false} : std::pair<u64, bool>{OrbisEnoent, true};
}

} // Anonymous namespace

void InstallSyscallFilter() {
    BuildProcInfoTemplate();
    // Everything except guest-issued GoldHEN/physhm syscalls is allowed. The guest calls
    // syscall 500 indirectly (rax = 0, number in rdi), so match both forms.
    constexpr u32 ip_hi = offsetof(seccomp_data, instruction_pointer) + 4;
    constexpr u32 arg0_lo = offsetof(seccomp_data, args[0]);
    constexpr u32 arg0_hi = offsetof(seccomp_data, args[0]) + 4;
    sock_filter filter[] = {
        /* 0 */ BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)),
        /* 1 */ BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_X86_64, 0, 13),
        /* 2 */ BPF_STMT(BPF_LD | BPF_W | BPF_ABS, ip_hi),
        /* 3 */ BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, GuestIpHighLimit, 11, 0),
        /* 4 */ BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
        /* 5 */ BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SysGoldHenSdk, 10, 0),
        /* 6 */ BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SysPhyshmOpen, 9, 0),
        /* 7 */ BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SysPhyshmUnlink, 8, 0),
        /* 8 */ BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 0, 0, 6),
        /* 9 */ BPF_STMT(BPF_LD | BPF_W | BPF_ABS, arg0_hi),
        /* 10 */ BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 0, 0, 4),
        /* 11 */ BPF_STMT(BPF_LD | BPF_W | BPF_ABS, arg0_lo),
        /* 12 */ BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SysGoldHenSdk, 3, 0),
        /* 13 */ BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SysPhyshmOpen, 2, 0),
        /* 14 */ BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SysPhyshmUnlink, 1, 0),
        /* 15 */ BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
        /* 16 */ BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRAP),
    };
    sock_fprog prog{
        .len = static_cast<unsigned short>(std::size(filter)),
        .filter = filter,
    };
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
        LOG_ERROR(Core, "GoldHEN: PR_SET_NO_NEW_PRIVS failed: {}", std::strerror(errno));
        return;
    }
    if (syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_TSYNC, &prog) != 0) {
        LOG_ERROR(Core, "GoldHEN: seccomp filter install failed: {}", std::strerror(errno));
        return;
    }
    LOG_INFO(Core, "GoldHEN: syscall filter installed (500/629/630 trap from guest code)");
}

bool HandleSigsys(void* siginfo, void* raw_context) {
    const auto* info = static_cast<siginfo_t*>(siginfo);
    if (info->si_code != SiCodeSeccomp) {
        return false;
    }
    auto& regs = static_cast<ucontext_t*>(raw_context)->uc_mcontext.gregs;
    // RAX holds -ENOSYS at this point; the trapped number comes from siginfo.
    u64 nr = static_cast<u64>(info->si_syscall);
    u64 args[3] = {static_cast<u64>(regs[REG_RDI]), static_cast<u64>(regs[REG_RSI]),
                   static_cast<u64>(regs[REG_RDX])};
    if (nr == 0) {
        // FreeBSD syscall(2): the real number is the first argument.
        nr = args[0];
        args[0] = args[1];
        args[1] = args[2];
        args[2] = static_cast<u64>(regs[REG_R10]);
    }

    std::pair<u64, bool> result;
    switch (nr) {
    case SysGoldHenSdk:
        result = HandleSdkCmd(args[0], reinterpret_cast<void*>(args[1]));
        break;
    case SysPhyshmOpen:
    case SysPhyshmUnlink:
        if (!Core::Physhm::IsEnabled()) {
            // No built-in creator: unchanged behaviour, as on a kernel without physhm.
            LOG_INFO(Core, "GoldHEN: syscall {} unsupported (ENOSYS)", nr);
            result = {OrbisEnosys, true};
        } else if (nr == SysPhyshmOpen) {
            result = HandlePhyshmOpen(args[0], args[1], args[2]);
        } else {
            result = HandlePhyshmUnlink(args[0]);
        }
        break;
    default:
        return false;
    }

    // FreeBSD convention: carry flag set means RAX holds an errno.
    regs[REG_RAX] = static_cast<greg_t>(result.first);
    if (result.second) {
        regs[REG_EFL] |= 1;
    } else {
        regs[REG_EFL] &= ~greg_t{1};
    }
    return true;
}

#else

void InstallSyscallFilter() {}

bool HandleSigsys(void*, void*) {
    return false;
}

#endif

} // namespace Core::GoldHen
