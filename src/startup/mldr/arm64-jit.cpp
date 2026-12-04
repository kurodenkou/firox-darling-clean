/*
 This file is part of Darling.
 Copyright (C) 2026 Darling Developers
 Licensed under GPLv3.
*/

#include "arm64-jit-internal.h"
#include "cpu/native-call.h"
#include "thunks/libsystem_generic.h"

extern "C" {
extern const boxarm_generic_thunk darling_memory_thunks[];
extern const unsigned long darling_memory_thunks_count;
}

static thread_local Arm64JitCallbacks* active_guest_syscall;

    void Arm64JitCallbacks::CallSVC(std::uint32_t svc_imm) {
        struct RestoreContext {
            Arm64JitCallbacks* previous;
            ~RestoreContext() { active_guest_syscall = previous; }
        } restore{active_guest_syscall};
        active_guest_syscall = this;

        switch (svc_imm) {
        case 0x80:
            if (static_cast<uint32_t>(jit_ptr->reg(16)) == 0x80000000u)
                handle_platform_syscall();
            else if (static_cast<int32_t>(jit_ptr->reg(16)) < 0)
                handle_mach_trap();
            else
                handle_unix_syscall(true);
            break;
        case 0x81:
            handle_unix_syscall(false);
            break;
        case 0x82:
            jit_ptr->set_reg(0, handle_kqueue_call());
            break;
        case 0x83: {
            // libSystem runs its parent hooks after a failed fork as well.
            const int result = fork_child_pending ? dserver_rpc_fork_wait_for_child() : 0;
            if (result != -EINTR)
                fork_child_pending = false;
            jit_ptr->set_reg(0, result);
            break;
        }
        case 0x84:
            handle_libm_call(false);
            break;
#ifdef MLDR_ARM64_X11
        case 0x85:
            handle_x11_display_call();
            break;
        case 0x86:
            handle_egl_call();
            break;
        case 0x88:
            handle_font_call();
            break;
        case 0x89:
            jit_ptr->set_reg(0, decode_tiff());
            break;
        case 0x8a:
            handle_gl_call();
            break;
#endif
        case 0x8b:
            handle_libm_call(true);
            break;
        case 0x8c: {
        const auto operation = jit_ptr->reg(16);
        if (operation >= darling_memory_thunks_count) {
            fprintf(stderr, "arm64 JIT: unknown memory operation %llu\n",
                    static_cast<unsigned long long>(operation));
            _exit(1);
        }
        const auto& thunk = darling_memory_thunks[operation];
        if (!boxarm::call_native_leaf(*jit_ptr, thunk.native, thunk.sig)) {
            fprintf(stderr, "arm64 JIT: invalid signature for %s\n", thunk.name);
            _exit(1);
        }
        break;
    }
    case 0x87:
            if (jit_ptr->reg(0))
                address_space_.dyld_lock.lock();
            else
                address_space_.dyld_lock.unlock();
            break;
        default:
            fprintf(stderr, "arm64 JIT: unknown SVC immediate #%u\n", svc_imm);
            jit_ptr->set_reg(0, (uint64_t)-1);
            break;
        }
    }

// ============================================================================
// arm64_jit_context
// ============================================================================
struct arm64_jit_context {
    std::shared_ptr<GuestAddressSpace> address_space = std::make_shared<GuestAddressSpace>();
    Arm64JitCallbacks callbacks{*address_space};
    std::unique_ptr<boxarm::Cpu> jit;
};

// ============================================================================
// Implementation
// ============================================================================

// Remap a data page from file if it's backed by one of the loaded segments.
extern "C" int mldr_arm64_s2c_reply(const dserver_s2c_call_t* call, size_t size,
                                     int fd, const dserver_s2c_replyhdr_t* header, void* reply) {
    return active_guest_syscall
        ? active_guest_syscall->s2c_reply(*call, size, fd, *header, reply) : -ENOSYS;
}

// ============================================================================
// arm64_jit_create / run / destroy
// ============================================================================

struct arm64_jit_context* arm64_jit_create(const struct arm64_load_info* info) {
    if (!info || !info->mapped_header) {
        fprintf(stderr, "arm64_jit_create: no load info\n");
        return nullptr;
    }

    auto ctx = std::unique_ptr<struct arm64_jit_context>(new struct arm64_jit_context());
    fprintf(stderr, "arm64_jit_create: ctx allocated\n");

    // Register segments
    for (int i = 0; i < info->nsegments; i++) {
        const auto& seg = info->segments[i];
        if (seg.vmsize == 0) continue;
        if (seg.vmaddr + info->slide != seg.host_base) {
            fprintf(stderr, "arm64 JIT: segment is not identity mapped\n");
            return nullptr;
        }
        ctx->callbacks.add_mapping(seg.vmaddr + info->slide, seg.vmsize,
            reinterpret_cast<uint8_t*>(seg.host_base));
    }

    auto& space = *ctx->address_space;
    // XNU ARM64 commpage fields used during libsyscall startup.
    constexpr uint64_t commpage_address = 0x0000000fffffc000ULL;
    cpu_set_t affinity;
    const auto available_cpus = static_cast<uint8_t>(sched_getaffinity(0, sizeof(affinity), &affinity) == 0
        ? std::clamp(CPU_COUNT(&affinity), 1, int{UINT8_MAX}) : 1);
    space.commpage[0x01e] = 3;  // layout version
    space.commpage[0x022] = available_cpus;  // configured CPUs
    space.commpage[0x025] = 12; // guest VM page shift
    space.commpage[0x034] = available_cpus;  // active CPUs
    space.commpage[0x035] = available_cpus;  // physical CPUs
    space.commpage[0x036] = available_cpus;  // logical CPUs
    space.commpage[0x037] = 12; // kernel VM page shift
    auto* commpage = space.commpage.data();
    {
        space.identity_commpage = mmap(reinterpret_cast<void*>(commpage_address), space.commpage.size(),
                                      PROT_READ | PROT_WRITE,
                                      MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
        if (space.identity_commpage == MAP_FAILED) {
            perror("arm64 JIT: mmap commpage");
            return nullptr;
        }
        if (reinterpret_cast<uintptr_t>(space.identity_commpage) != commpage_address) {
            fprintf(stderr, "arm64 JIT: identity commpage address unavailable\n");
            return nullptr;
        }
        commpage = static_cast<uint8_t*>(space.identity_commpage);
        std::memcpy(commpage, space.commpage.data(), space.commpage.size());
    }
    ctx->callbacks.add_mapping(commpage_address, space.commpage.size(), commpage);

    // Register stack
    if (info->stack_host_addr && info->stack_alloc_size > 0) {
        ctx->callbacks.add_mapping(reinterpret_cast<uintptr_t>(info->stack_host_addr),
                                   info->stack_alloc_size,
                                   info->stack_host_addr);
    }

    for (char** strings : {info->argv, info->envp}) {
        for (char** item = strings; item && *item; ++item) {
            auto* host = reinterpret_cast<uint8_t*>(*item);
            ctx->callbacks.add_mapping(reinterpret_cast<uintptr_t>(host), std::strlen(*item) + 1, host);
        }
    }

    ctx->callbacks.root_path = info->root_path ? info->root_path : "";
    ctx->callbacks.set_entry(info->entry_point, info->stack_top);
    ctx->jit = std::make_unique<boxarm::Cpu>([callbacks = &ctx->callbacks](boxarm::Cpu&, uint32_t immediate) {
        callbacks->CallSVC(immediate);
    }, 256u << 20, 1'000'000'000);
    ctx->callbacks.attach_cpu(*ctx->jit);

    return ctx.release();
}

bool arm64_jit_run(struct arm64_jit_context* ctx) {
    if (!ctx) return false;
    ctx->jit->set_pc(ctx->callbacks.entry_pc());
    ctx->jit->set_sp(ctx->callbacks.entry_sp());

    // Set up x14 (TLS base, common in arm64e), x18 (platform register)
    // and other startup registers per ARM64 calling convention
    // x0 = argc, x1 = argv, x2 = envp, x3 = apple (not used for direct entry)
    
    fprintf(stderr, "arm64 JIT: launching with PC=0x%lx SP=0x%lx\n",
    		        (unsigned long)ctx->callbacks.entry_pc(),
    		        (unsigned long)ctx->callbacks.entry_sp());
    	fprintf(stderr, "arm64 JIT: about to call ctx->jit.Run()\n");
    if (getenv("DARLING_ARM64_SAMPLE")) {
        ctx->jit->set_interrupt_hook([&](boxarm::Cpu&) { ctx->callbacks.sample_guest(); });
        std::mutex mutex;
        std::condition_variable wake;
        bool finished = false;
        std::thread sampler([&] {
            std::unique_lock lock(mutex);
            for (unsigned index = 0; index < 90; ++index) {
                if (wake.wait_for(lock, std::chrono::milliseconds(3007), [&] { return finished; }))
                    break;
                ctx->jit->interrupt();
            }
        });
        ctx->jit->run();
        {
            std::lock_guard lock(mutex);
            finished = true;
        }
        wake.notify_one();
        sampler.join();
        ctx->jit->set_interrupt_hook({});
    } else {
        ctx->jit->run();
    }
    	fprintf(stderr, "arm64 JIT: Run() returned\n");

    return ctx->callbacks.thread_exited;
}

void arm64_jit_destroy(struct arm64_jit_context* ctx) { delete ctx; }

bool arm64_jit_register_hostcall_page(struct arm64_jit_context*,
                                       uint64_t, uint64_t) { return false; }
