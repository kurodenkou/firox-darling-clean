/*
 This file is part of Darling.
 Copyright (C) 2026 Darling Developers
 Licensed under GPLv3.
*/

// Runs guest.bin (built from guest.c) on a BoxArm CPU and answers its
// syscalls with the ARM64 loader's signal module, the way
// arm64-jit-syscalls.cpp and arm64-jit-kqueue.cpp do, but without
// darlingserver. Syscalls 3 and 900-914 are the test's own.
#include "arm64-jit-signals.h"

#include <sys/mman.h>
#include <sys/signalfd.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <thread>
#include <vector>

static int checks, failures;
static std::atomic<pid_t> helper_tid{0};
static pid_t main_tid;
static std::atomic<bool> stop_helper{false};

static void helper() {
    // A host thread without a guest CPU, like a native library's.
    // Takes SIGUSR1 only: SIGUSR2 tests need every thread to block it.
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGUSR2);
    pthread_sigmask(SIG_SETMASK, &mask, nullptr);
    helper_tid = static_cast<pid_t>(syscall(SYS_gettid));
    while (!stop_helper) std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

int main(int argc, char** argv) {
    std::ifstream in(argc > 1 ? argv[1] : "guest.bin", std::ios::binary);
    std::vector<char> blob((std::istreambuf_iterator<char>(in)), {});
    auto* base = static_cast<uint8_t*>(mmap(nullptr, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    auto* stack = static_cast<uint8_t*>(mmap(nullptr, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    std::memcpy(base, blob.data(), blob.size());
    main_tid = static_cast<pid_t>(syscall(SYS_gettid));
    std::thread h(helper);
    while (!helper_tid) std::this_thread::yield();

    const arm64_signals::GuestMemory memory = [](uint64_t a, size_t) { return a >= 4096; };
    bool exited = false;
    int exit_code = -1;
    boxarm::Cpu cpu([&](boxarm::Cpu& c, uint32_t imm) {
        if (imm != 0x80) { fprintf(stderr, "svc %u\n", imm); c.halt(); return; }
        const uint64_t n = c.reg(16);
        uint64_t a[3] = {c.reg(0), c.reg(1), c.reg(2)};
        auto ret = [&](uint64_t v) { c.set_reg(0, v); c.set_carry(false); };
        auto err = [&](int e) { c.set_reg(0, e); c.set_carry(e != 0); };
        switch (n) {
        case 1: exited = true; exit_code = int(a[0]); c.halt(); break;
        case 3:
            checks++;
            if (!a[0]) { failures++; fprintf(stderr, "FAIL guest.c:%lu\n", (unsigned long)a[1]); }
            break;
        case 37: syscall(SYS_tgkill, getpid(), main_tid, guest_signals[a[1]]); ret(0); break;
        case 46:
            err(arm64_signals::sigaction(unsigned(a[0]),
                                         reinterpret_cast<const arm64_signals::GuestSigactionIn*>(a[1]),
                                         reinterpret_cast<arm64_signals::GuestSigaction*>(a[2])));
            break;
        case 48: {
            constexpr int modes[] = {SIG_BLOCK, SIG_UNBLOCK, SIG_SETMASK};
            sigset_t before, next;
            pthread_sigmask(SIG_SETMASK, nullptr, &before);
            if (a[1]) {
                next = before;
                if (a[0] != 3) sigemptyset(&next);
                apply_guest_signal_mask(next, *reinterpret_cast<uint32_t*>(a[1]), a[0] == 3);
                pthread_sigmask(modes[a[0] - 1], &next, nullptr);
            }
            if (a[2]) *reinterpret_cast<uint32_t*>(a[2]) = host_to_guest_signal_mask(before);
            arm64_signals::mask_changed(c);
            ret(0);
            break;
        }
        case 52: {
            sigset_t p;
            sigpending(&p);
            *reinterpret_cast<uint32_t*>(a[0]) = host_to_guest_signal_mask(p) | arm64_signals::pending();
            ret(0);
            break;
        }
        case 53:
            err(arm64_signals::sigaltstack(c, reinterpret_cast<const arm64_signals::GuestStack*>(a[0]),
                                           reinterpret_cast<arm64_signals::GuestStack*>(a[1])));
            break;
        case 111: {
            sigset_t original, mask;
            pthread_sigmask(SIG_SETMASK, nullptr, &original);
            mask = original;
            const uint32_t guest_mask = *reinterpret_cast<uint32_t*>(a[0]);
            apply_guest_signal_mask(mask, guest_mask, true);
            if (!(arm64_signals::pending() & ~guest_mask)) sigsuspend(&mask);
            pthread_sigmask(SIG_SETMASK, &mask, nullptr);
            arm64_signals::suspended(c, original);
            err(4);
            break;
        }
        case 910: ret(uint64_t(int64_t(arm64_signals::watch(-1, uint32_t(a[0]), SFD_NONBLOCK)))); break;
        case 911: {  // read a watch: number of records, first signal number
            signalfd_siginfo records[8];
            const ssize_t got = read(int(a[0]), records, sizeof(records));
            const long count = got > 0 ? got / long(sizeof(records[0])) : 0;
            if (count) *reinterpret_cast<int*>(a[1]) = int(records[0].ssi_signo);
            ret(uint64_t(count));
            break;
        }
        case 912: ret(arm64_signals::unwatch(int(a[0])) ? 0 : 1); break;
        case 913:
            kill(getpid(), guest_signals[a[0]]);
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            ret(0);
            break;
        case 914: {  // is the host disposition SIG_IGN?
            struct sigaction host {};
            sigaction(guest_signals[a[0]], nullptr, &host);
            ret(host.sa_handler == SIG_IGN);
            break;
        }
        case 184:
            if (int e = arm64_signals::sigreturn(c, a[0], a[1], memory)) err(e);
            break;
        case 900:
            syscall(SYS_tgkill, getpid(), helper_tid.load(), SIGUSR1);
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            ret(0);
            break;
        case 901:
            std::thread([] {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                syscall(SYS_tgkill, getpid(), main_tid, SIGUSR1);
            }).detach();
            ret(0);
            break;
        default: fprintf(stderr, "unknown syscall %lu\n", (unsigned long)n); c.halt();
        }
    });
    cpu.set_interrupt_hook([&](boxarm::Cpu& c) { arm64_signals::deliver(c, memory); });
    cpu.set_pc(reinterpret_cast<uint64_t>(base));
    cpu.set_sp(reinterpret_cast<uint64_t>(stack + (1 << 20)));
    {
        arm64_signals::ThreadScope scope(cpu);
        cpu.run();
    }
    stop_helper = true;
    h.join();
    printf("exited %d (code %d), %d checks, %d failed\n", exited, exit_code, checks, failures);
    return !(exited && exit_code == 0 && failures == 0 && checks >= 18);
}
