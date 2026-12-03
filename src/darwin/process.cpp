#include "darwin/process.h"

#include <sys/mman.h>

#include <cerrno>
#include <cstring>

#include "log.h"

namespace boxarm {

namespace {

constexpr uint64_t kDefaultStackSize = 8ull << 20;  // macOS main-thread default
constexpr uint64_t kGuardSize = 64ull << 10;
constexpr uint64_t kPage = 4096;

void* map_anon(uint64_t size, int prot, const char* what) {
    void* p = ::mmap(nullptr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) fatal("cannot allocate %s: %s", what, std::strerror(errno));
    return p;
}

// Returning from main() lands here: `svc #kMainReturnSvc`, which runs the
// libSystem exit path (atexit handlers) with x0 as the status, as dyld's
// start does by calling exit().
constexpr uint32_t kMainReturnSvc = 0xb0c;
constexpr uint32_t kExitTrampoline[] = {0xd4000001 | (kMainReturnSvc << 5), 0xd4000001 | (kMainReturnSvc << 5)};

class StackBuilder {
public:
    explicit StackBuilder(uint64_t top) : cur_(top) {}

    uint64_t push_string(const std::string& s) {
        cur_ -= s.size() + 1;
        std::memcpy(reinterpret_cast<void*>(cur_), s.c_str(), s.size() + 1);
        return cur_;
    }
    uint64_t cur() const { return cur_; }

private:
    uint64_t cur_;
};

}  // namespace

Process::Process(macho::Program program, std::unique_ptr<ThunkManager> thunks,
                 std::unique_ptr<SyscallBackend> backend)
    : program_(std::move(program)), thunks_(std::move(thunks)), backend_(std::move(backend)) {}

Process::~Process() = default;

void Process::handle_svc(Cpu& cpu, uint32_t imm) {
    switch (imm) {
    case 0x80: dispatch_svc(*this, *backend_, cpu, imm); break;
    case kThunkSvc: thunks_->invoke(*this, cpu); break;
    case kCallbackReturnSvc: cpu.halt(); break;
    case kMainReturnSvc: libsystem_main_returned(*this, cpu, static_cast<int>(cpu.reg(0))); break;
    default: dispatch_svc(*this, *backend_, cpu, imm); break;  // reports the bad svc
    }
}

Cpu& Process::nested_cpu(int depth) {
    if (depth < 1) fatal("nested_cpu(%d)", depth);
    if (depth > 64) fatal("guest callbacks nested more than 64 deep");
    while (static_cast<int>(nested_.size()) < depth)
    {
        nested_.push_back(std::make_unique<Cpu>([this](Cpu& cpu, uint32_t imm) { handle_svc(cpu, imm); },
                                                32u << 20));
        nested_.back()->set_interrupt_hook(deliver_signals);
    }
    return *nested_[depth - 1];
}

void Process::invalidate(uint64_t addr, uint64_t size) {
    if (main_cpu_) main_cpu_->invalidate(addr, size);
    for (auto& c : nested_) c->invalidate(addr, size);
}

void Process::request_exit(int status, Cpu& cpu) {
    exit_status_ = status;
    exited_ = true;
    cpu.halt();
}

void Process::setup_main_thread(Cpu& cpu, const std::vector<std::string>& argv, char** envp) {
    // Stack, with an inaccessible guard region below it.
    uint64_t stack_size = image().stack_size ? image().stack_size : kDefaultStackSize;
    stack_size = (stack_size + kPage - 1) & ~(kPage - 1);
    auto* base = static_cast<uint8_t*>(map_anon(stack_size + kGuardSize, PROT_NONE, "guest stack"));
    if (::mprotect(base + kGuardSize, stack_size, PROT_READ | PROT_WRITE) != 0)
        fatal("mprotect(stack): %s", std::strerror(errno));
    const uint64_t stack_top = reinterpret_cast<uint64_t>(base) + kGuardSize + stack_size;
    BOXARM_INFO("stack %#lx-%#lx", stack_top - stack_size, stack_top);

    // Strings first (highest addresses), then the pointer vectors.
    StackBuilder sb(stack_top);
    std::vector<uint64_t> argv_ptrs, env_ptrs, apple_ptrs;
    for (const auto& a : argv) argv_ptrs.push_back(sb.push_string(a));
    for (char** e = envp; e && *e; e++) env_ptrs.push_back(sb.push_string(*e));
    apple_ptrs.push_back(sb.push_string("executable_path=" + image().path));

    // Pointer area: [mach_header]? argc argv... 0 envp... 0 apple... 0
    const bool push_mh = image().entry_is_main;  // dyld-style start receives the header
    const size_t nwords = (push_mh ? 1 : 0) + 1 + argv_ptrs.size() + 1 + env_ptrs.size() + 1 + apple_ptrs.size() + 1;
    uint64_t sp = (sb.cur() - nwords * 8) & ~uint64_t(15);
    auto* w = reinterpret_cast<uint64_t*>(sp);
    if (push_mh) *w++ = image().mach_header;
    *w++ = argv_ptrs.size();
    const uint64_t argv_addr = reinterpret_cast<uint64_t>(w);
    for (auto p : argv_ptrs) *w++ = p;
    *w++ = 0;
    const uint64_t env_addr = reinterpret_cast<uint64_t>(w);
    for (auto p : env_ptrs) *w++ = p;
    *w++ = 0;
    const uint64_t apple_addr = reinterpret_cast<uint64_t>(w);
    for (auto p : apple_ptrs) *w++ = p;
    *w++ = 0;

    guest_argc = static_cast<int>(argv_ptrs.size());
    guest_argv = argv_addr;
    guest_envp = env_addr;
    guest_progname = argv_ptrs.empty() ? 0 : argv_ptrs[0];
    guest_apple = apple_addr;

    // Thread-specific data: Darwin's libpthread finds it through TPIDRRO_EL0.
    cpu.tpidrro_el0() = reinterpret_cast<uint64_t>(map_anon(kPage, PROT_READ | PROT_WRITE, "TSD"));

    cpu.set_sp(sp);
    cpu.set_pc(image().entry);
    if (image().entry_is_main) {
        auto* tramp = static_cast<uint32_t*>(map_anon(kPage, PROT_READ | PROT_WRITE, "exit trampoline"));
        std::memcpy(tramp, kExitTrampoline, sizeof(kExitTrampoline));
        ::mprotect(tramp, kPage, PROT_READ);
        cpu.set_reg(0, argv_ptrs.size());
        cpu.set_reg(1, argv_addr);
        cpu.set_reg(2, env_addr);
        cpu.set_reg(3, apple_addr);
        cpu.set_reg(30, reinterpret_cast<uint64_t>(tramp));
    }
}

void Process::run_initializers() {
    // As dyld does: dependencies first, each image's initializers in order,
    // with (argc, argv, envp, apple, program vars).
    for (const auto* img : program_.init_order) {
        for (uint64_t fn : img->initializers) {
            if (exited_) return;
            BOXARM_INFO("initializer %#lx (%s)", fn, img->path.c_str());
            call_guest(fn, {static_cast<uint64_t>(guest_argc), guest_argv, guest_envp, guest_apple, 0});
        }
    }
}

int Process::run(const std::vector<std::string>& argv, char** envp) {
    main_cpu_ = std::make_unique<Cpu>([this](Cpu& cpu, uint32_t imm) { handle_svc(cpu, imm); });
    main_cpu_->set_interrupt_hook(deliver_signals);
    setup_main_thread(*main_cpu_, argv, envp);
    current_thread() = GuestThread{};
    current_thread().proc = this;
    current_thread().cpu = main_cpu_.get();
    libsystem_process_started(*this);
    run_initializers();
    if (!exited_) main_cpu_->run();
    current_thread() = GuestThread{};
    return exited_ ? exit_status_ : 0;
}

}  // namespace boxarm
