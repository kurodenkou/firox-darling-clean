// Box64-style "wrapped libraries": guest imports bind to tiny arm64 stubs
// (`svc #kThunkSvc; ret`). The svc lands here, the arguments are marshalled
// from the Apple arm64 calling convention to x86_64 SysV and a native
// function runs. Native library code = native speed.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "macho/loader.h"

namespace boxarm {

class Cpu;
class Process;
class ThunkManager;

constexpr uint32_t kThunkSvc = 0xb0a;           // guest called a thunk stub
constexpr uint32_t kCallbackReturnSvc = 0xb0b;  // guest callback returned to native code

// ---------------------------------------------------------------------------
// Signatures. Return type, ':', named argument types, optional '.' and the
// types of variadic arguments (read from the stack, 8 bytes each, as the
// Apple arm64 ABI passes them).
//
//   v void   i int32   u uint32   l int64/long   L uint64/size_t   p pointer
//   f float  d double   F FILE* (Darwin facade <-> host FILE*, see darwin/stdio.h)
//   V  printf-style varargs (format = previous argument)
//   A  printf-style va_list argument (format = previous argument)
//   W  scanf-style varargs   B  scanf-style va_list argument
//
// e.g. "L:p" strlen, "i:pV" printf, "i:pA" vprintf, "i:pi.i" open.
// ---------------------------------------------------------------------------

struct CallCtx;
using ThunkHandler = void (*)(CallCtx&);

struct ThunkDef {
    std::string name;       // C name, without the Mach-O leading underscore
    std::string sig;        // for the generic handler (and documentation)
    void* native = nullptr; // native function for the generic handler
    ThunkHandler handler = nullptr;  // custom handler; nullptr = generic
    const void* data = nullptr;      // handler-specific
    bool raw_name = false;           // `name` is already the Mach-O spelling (asm symbols)

    // Filled in by ThunkManager::add for generic thunks whose signature is
    // only integer/pointer arguments (at most 6, no varargs): called
    // directly without re-parsing `sig`.
    int8_t fast_nargs = -1;
    char fast_ret = 0;
    char fast_args[6] = {};
};

struct DataDef {
    std::string name;
    size_t size;
    void (*init)(void* cell);
    // If set, the symbol binds to this object instead of a fresh cell (the
    // Objective-C runtime's class objects); size and init are ignored.
    void* (*address)() = nullptr;
};

// Native argument lists for x86_64 SysV: integer class and SSE class.
struct NativeArgs {
    static constexpr int kMaxInt = 16, kMaxFp = 8;
    uint64_t ints[kMaxInt] = {};
    uint64_t fps[kMaxFp] = {};  // raw bits; floats in the low 32
    int nint = 0, nfp = 0;

    void add_int(uint64_t v);
    void add_fp(uint64_t bits);
};

uint64_t call_native_int(void* fn, const NativeArgs& a);
uint64_t call_native_fp(void* fn, const NativeArgs& a);  // returns xmm0 bits

// Reads guest arguments in order following AAPCS64 as modified by Apple:
// x0-x7 / v0-v7, then the stack, where named arguments are packed at their
// natural size and alignment and variadic ones take 8-byte slots.
class GuestArgReader {
public:
    explicit GuestArgReader(Cpu& cpu);
    uint64_t next_int(int size = 8);
    uint64_t next_fp(int size = 8);
    uint64_t* varargs();  // first variadic slot (after the named stack args)

private:
    Cpu& cpu_;
    int ngrn_ = 0, nsrn_ = 0;
    uint64_t stack_off_ = 0;
};

struct CallCtx {
    Process& proc;
    Cpu& cpu;
    const ThunkDef& def;

    uint64_t arg(int i) const;       // x0..x7
    uint64_t fp_arg(int i) const;    // v0..v7 low 64 bits
    uint64_t* stack() const;         // guest sp
    void ret(uint64_t v);
    void ret_fp(uint64_t bits);
};

// printf/scanf marshalling: classifies conversions in `fmt`, pulls the
// matching 8-byte slots from `slots`, and appends them to `out`. May rewrite
// the format (Apple long double == double); returns the format to pass.
const char* marshal_printf(const char* fmt, const uint64_t* slots, NativeArgs& out, std::string& storage);
void marshal_scanf(const char* fmt, const uint64_t* slots, NativeArgs& out, std::string& storage);

// Runs guest code at `fn` from inside a native call (callbacks: qsort
// comparators, atexit handlers, pthread_once...). Returns x0.
uint64_t call_guest(uint64_t fn, std::initializer_list<uint64_t> args);

class ThunkManager {
public:
    ThunkManager();

    void add(ThunkDef def);
    void add_data(DataDef def);

    // Binds an import to a stub or data cell. Unknown symbols get a stub that
    // reports the name if the guest ever calls it.
    uint64_t resolve(const macho::BindRequest& req);

    // svc #kThunkSvc entry point.
    void invoke(Process& proc, Cpu& cpu);

    // A stub for a function that has no symbol (method implementations,
    // imp_implementationWithBlock). `def` must outlive the process.
    // Thread-safe.
    uint64_t make_stub(const ThunkDef* def, const std::string& name);

    uint64_t callback_return_stub() const { return stub_base_; }
    void* data_cell(const std::string& name) const;  // after resolve(); nullptr if never bound

    // Every exported name, Mach-O spelling, sorted (for libSystem.tbd).
    std::vector<std::string> exported_names() const;
    const std::vector<std::string>& unimplemented() const { return missing_; }

private:
    struct Stub {
        const ThunkDef* def;  // nullptr = unimplemented
        std::string name;
    };

    uint64_t new_stub(const ThunkDef* def, const std::string& name);

    std::unordered_map<std::string, ThunkDef> funcs_;    // key: Mach-O name
    std::unordered_map<std::string, DataDef> data_;      // key: Mach-O name
    std::unordered_map<std::string, uint64_t> bound_;    // key: Mach-O name -> address
    std::vector<Stub> stubs_;  // reserved up front: invoke() reads it without a lock
    std::mutex stub_mu_;
    std::vector<std::string> missing_;
    uint64_t stub_base_ = 0, stub_cap_ = 0;
    uint8_t* data_base_ = nullptr;
    size_t data_used_ = 0, data_cap_ = 0;
};

// The guest thread currently executing on this host thread.
struct GuestThread {
    Process* proc = nullptr;
    Cpu* cpu = nullptr;
    int depth = 0;
    bool exiting = false;   // pthread_exit in progress: unwind every Cpu of this thread
    uint64_t entry_sp = 0;  // SP the innermost call_guest() started at (depth > 0)
    // A longjmp from a nested callback to a frame of an outer Cpu (signal
    // handlers leaving via siglongjmp): applied by whoever made the call.
    struct {
        bool active = false;
        uint64_t buf[24];
        int val = 0;
    } unwind;
};
GuestThread& current_thread();

// Applies a setjmp buffer to `cpu` (and restores its saved signal mask).
void apply_longjmp(Cpu& cpu, const uint64_t* buf, int val);
// After a call_guest() returned on `cpu`: performs or forwards a pending
// cross-Cpu longjmp. True if `cpu` must stop (it was forwarded outward).
bool finish_unwind(Cpu& cpu);

// Darwin errno for the current thread; __error() returns its address.
int* darwin_errno_location();

// Populates `m` with every libSystem export boxARM implements.
void register_libsystem(ThunkManager& m);
void register_libsystem_posix(ThunkManager& m);  // called by register_libsystem
void register_exec(ThunkManager& m);             // called by register_libsystem
void register_signals(ThunkManager& m);          // called by register_libsystem
void register_threads(ThunkManager& m);          // called by register_libsystem
void register_zlib(ThunkManager& m);             // called by register_libsystem (libz.1.dylib)
// Guest threads (threads.cpp).
void threads_process_started(Process& proc);  // on the main thread, before guest code runs
bool threads_main_exited();                   // the main thread called pthread_exit
int threads_alive();                          // secondary threads still running
void threads_wait_all();
void threads_main_exit_hooks();               // TLV/TSD destructors of the calling thread
// Starts a detached host thread set up as a guest thread (guest stack, TSD,
// a Cpu for call_guest) that runs `body`. Asynchronous signals are blocked
// on it. False if it could not be created.
bool start_guest_worker(std::function<void()> body, uint64_t stack_size = 512u << 10);
void register_blocks(ThunkManager& m);           // called by register_libsystem
// Objective-C runtime (objc.cpp): libobjc.A.dylib. Registered separately
// from libSystem (it has its own .tbd).
void register_objc(ThunkManager& m);
void objc_map_images(const macho::Program& program);  // all images, before any initializer
void objc_call_loads(const macho::LoadedImage& img);  // +load methods, before img's initializers
// The class objects blocks point at: 0 stack, 1 malloc, 2 global, 3 auto,
// 4 finalizing, 5 weak __block variable.
void* objc_block_class(int kind);
// Autorelease pool push/pop for native code (GCD workers wrap each item).
uint64_t objc_pool_push();
void objc_pool_pop(uint64_t token);
void register_dispatch(ThunkManager& m);         // called by register_libsystem
// Blocks runtime (blocks.cpp): _Block_copy / _Block_release on guest blocks.
uint64_t block_copy(uint64_t block);
void block_release(uint64_t block);
// Guest signal sources (dispatch.cpp <-> signals.cpp).
void signal_sources_fire(int dsig);           // from deliver_signals, outside signal context
void signal_source_watch(int dsig, bool on);  // keep a host handler installed for dsig
void poll_guest_signals();                    // deliver pending signals now (blocking thunks)
// Delivers pending guest signals on `cpu` (its interrupt hook).
void deliver_signals(Cpu& cpu);

// boxarm options a re-launched Mach-O child should get (exec.cpp).
void set_exec_launcher(std::vector<std::string> options);

}  // namespace boxarm
