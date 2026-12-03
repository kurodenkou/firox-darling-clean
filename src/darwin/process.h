#pragma once

#include <memory>
#include <thread>
#include <string>
#include <vector>

#include "cpu/cpu.h"
#include "darwin/syscalls.h"
#include "macho/loader.h"
#include "thunks/thunks.h"

namespace boxarm {

// A guest macOS process: the loaded image, its main thread, the thunks its
// imports are bound to, and how traps are serviced.
class Process {
public:
    Process(macho::Program program, std::unique_ptr<ThunkManager> thunks, std::unique_ptr<SyscallBackend> backend);
    ~Process();

    // Builds the initial stack and registers, runs the main thread, returns
    // the guest exit status.
    int run(const std::vector<std::string>& argv, char** envp);

    void request_exit(int status, Cpu& cpu);
    const macho::LoadedImage& image() const { return program_.main(); }
    const macho::Program& program() const { return program_; }
    ThunkManager& thunks() { return *thunks_; }

    // CPU used for guest callbacks at nesting depth `depth` (>= 1), on the
    // calling host thread.
    Cpu& nested_cpu(int depth);
    // A fresh guest CPU wired to this process (svc dispatch, signals).
    std::unique_ptr<Cpu> new_cpu(size_t code_cache_size = 128u << 20);
    // Frees the calling host thread's callback CPUs (thread exit).
    void release_thread_cpus();

    // Guest code in [addr, addr+size) changed: drop translations everywhere.
    void invalidate(uint64_t addr, uint64_t size);

    // The guest's own argc/argv/envp/progname (for _NSGetArgv & co.).
    int guest_argc = 0;
    uint64_t guest_argv = 0, guest_envp = 0, guest_progname = 0, guest_apple = 0;
    uint64_t guest_stack_top = 0, guest_stack_size = 0;  // main thread

private:
    void setup_main_thread(Cpu& cpu, const std::vector<std::string>& argv, char** envp);
    void handle_svc(Cpu& cpu, uint32_t imm);
    void run_initializers();

    macho::Program program_;
    std::unique_ptr<ThunkManager> thunks_;
    std::unique_ptr<SyscallBackend> backend_;
    std::unique_ptr<Cpu> main_cpu_;
    std::thread::id main_thread_;
    int exit_status_ = 0;
    bool exited_ = false;
};

// Set up by Process before the guest runs: libSystem state that depends on
// the process (argv cells, program name).
void libsystem_process_started(Process& proc);

// main() returned `status`: run the guest's atexit handlers, then exit.
void libsystem_main_returned(Process& proc, Cpu& cpu, int status);

}  // namespace boxarm
