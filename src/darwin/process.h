#pragma once

#include <memory>
#include <string>
#include <vector>

#include "cpu/cpu.h"
#include "darwin/syscalls.h"
#include "macho/loader.h"

namespace boxarm {

// A guest macOS process: the loaded image, its main thread and how traps
// are serviced.
class Process {
public:
    Process(macho::LoadedImage image, std::unique_ptr<SyscallBackend> backend);
    ~Process();

    // Builds the initial stack and registers, runs the main thread, returns
    // the guest exit status.
    int run(const std::vector<std::string>& argv, char** envp);

    void request_exit(int status, Cpu& cpu);
    const macho::LoadedImage& image() const { return image_; }

private:
    void setup_main_thread(Cpu& cpu, const std::vector<std::string>& argv, char** envp);

    macho::LoadedImage image_;
    std::unique_ptr<SyscallBackend> backend_;
    std::unique_ptr<Cpu> main_cpu_;
    int exit_status_ = 0;
    bool exited_ = false;
};

}  // namespace boxarm
