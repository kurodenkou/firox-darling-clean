# Plan: incorporating firox-darling-clean into boxARM

The original proposal was based on reading Darling commit `767cf1fe`.
The verification section records subsequent builds and measurements.
[kurodenkou/firox-darling-clean](https://github.com/kurodenkou/firox-darling-clean)

## Verification so far

The standalone BoxArm build links against `boxarm-cpu` and passes its 23
tests on Fedora 45 x86-64. The Darling fork builds with both ARM64 options.
Darling's ARM64 loader uses `boxarm-cpu` with identity-mapped fastmem.
Use `BOXARM_NO_FASTMEM=1` to measure the shared core's callback mode.

Configure the BoxArm build with the path to an installed Darling launcher
to build the guest benchmark and register both runtime test suites.

```sh
cmake -S . -B build -DBOXARM_DARLING_EXECUTABLE=/usr/local/bin/darling
cmake --build build
ctest --test-dir build -LE darling --output-on-failure
ctest --test-dir build -L darling --output-on-failure
BOXARM_DARLING_EXECUTABLE=/usr/local/bin/darling python3 tests/benchmark_darling.py build
```

The ARM64 memory benchmark produced the same checksum with callbacks and
fastmem. Five timed runs in each mode had medians of 0.431 s with callbacks
and 0.280 s with fastmem. The benchmark uses the Darwin exit syscall
directly because the baseline fails during normal libc exit. The shared
conformance tests exercise the installed Darling runtime. The callback baseline failed
eight checks and timed out in the dispatch test. VLC emitted matching PCM
in both modes, then hung before finalizing the WAV headers. Sublime did
not open a window in the baseline smoke test.

BoxArm uses GPLv3. Darling normally builds the pinned BoxArm submodule and
accepts `BOXARM_SOURCE_DIR` for development against another checkout.
The numbers above were measured with the original Darling JIT. The shared
core produced medians of 0.340 s with callbacks and 0.339 s with fastmem
on the same workload. The two modes produced the same checksum.

## Summary

The two projects solve the same problem from opposite ends. The fork runs
the entire macOS userland as emulated arm64 code on top of Darling; boxARM
emulates only the app and runs system libraries natively. Rather than
merging the codebases, give each a role: **Darling is the OS layer, and
boxARM's CPU core becomes the engine for both** — which is what
[DESIGN.md](DESIGN.md) already says ("Darling = OS layer, boxARM = CPU
layer").

## What the fork does

- **Darling's userland, built a second time for arm64.** dyld, libSystem,
  objc4, CoreFoundation, Foundation, Cocotron's AppKit, CoreAudio and other
  frameworks get arm64 builds, which `make install` merges in as arm64
  slices (`src/arm64-slices`). An arm64 app therefore runs entirely
  emulated, system libraries included. The changes are about 45 patches to
  Darling's submodules (`patches/`; the largest are Cocotron/AppKit with
  ~1,900 added lines, xnu, CoreFoundation and Foundation) plus framework
  changes in the main tree.
- **A Dynarmic JIT inside mldr** (`src/startup/mldr/arm64-jit.cpp`, about
  4,800 lines in one file):
  - About 326 Darwin syscall and Mach-trap cases, handled in the JIT. Mach
    IPC goes to darlingserver over Darling's RPC.
  - Private host-call SVCs: `0x82` kqueue, `0x84` libm, `0x85`–`0x8a`
    X11/EGL/fontconfig/FreeType/TIFF/GL, `0x87` the dyld lock. Darling's
    arm64 libraries reach Linux libraries through small `svc` stubs
    (e.g. `src/frameworks/OpenGL/arm64-gl.S`, `src/libm/Source/ARM/jit_libm.c`).
  - Guest memory goes through a mapping table (guest address → host
    pointer, with a per-page cache). There is no fastmem: every guest load
    and store is a C++ callback.
  - Like boxARM, it emulates LSE atomics, CASP and RCpc loads in Dynarmic's
    interpreter fallback. It also treats XPACI/XPACD as no-ops, which
    boxARM does not yet.
- **App-specific fixes.** The README credits VLC, Sublime Text and iTerm2.
  The code shows VLC's plugin-cache writes, an EGL per-thread context fix in
  `src/frameworks/OpenGL/OpenGL.c`, and much of the Cocotron patch.

## How the two compare

| | firox-darling-clean | boxARM |
|---|---|---|
| What runs emulated | the app and the whole system userland | only the app's code |
| System libraries | Darling's, built for arm64 | native thunks to glibc, plus native runtimes for blocks, GCD and Objective-C |
| GUI and Foundation | yes: Foundation, Cocotron AppKit, X11 | none |
| Memory access | callback per access | fastmem over an identity map |
| Dependencies | all of Darling: darlingserver, prefix, 149 submodules | none: one binary |
| Tests | no arm64 tests in the repo | 25 ctest cases, guest programs built on Linux |

The fork gets breadth, because a real AppKit and Foundation exist. It pays
in speed: memcpy, `objc_msgSend` and Cocotron's software rendering all run
emulated, with a callback on every memory access. boxARM is fast where it
applies, but has no AppKit or Foundation to call.

## Plan

### Phase 0: decisions before writing code

- **License.** Darling is GPLv3. boxARM has no LICENSE file yet. Moving code
  either way, or linking boxARM's core into mldr, makes the combined work
  GPLv3. Choose boxARM's license first.
- **Repository layout.** Make boxARM's CPU core a library that the fork
  pulls in as a submodule, replacing `build-dynarmic.sh`.
- **One Dynarmic.** The fork builds lioncash/dynarmic and installs it in
  `/usr/local`; boxARM pins yuzu-mirror/dynarmic as a submodule. Use one
  pinned version, with any patches carried in one place.

### Phase 1: extract `libboxarm-cpu` from boxARM

- **What moves into the library:**
  - `Cpu`: fastmem, identity map, the shared exclusive monitor, per-thread
    CPUs, deferred cross-thread code invalidation;
  - the LSE/CASP/RCpc emulation;
  - the interrupt hook used for signal delivery;
  - nested `call_guest`.
- **API:** a small C interface: create, run, register an SVC handler,
  register an interrupt hook.
- **Taken from the fork:** XPACI/XPACD as no-ops, and its counter settings
  (`cntfrq`, wall-clock `cntpct`).
- **Done when:** standalone boxARM uses the library unchanged and every
  existing test passes.

### Phase 2: port the fork's JIT onto `libboxarm-cpu`

- **Memory:** replace `Arm64JitCallbacks`' memory callbacks and the mapping
  table with identity mapping. Load segments at their real addresses (dyld
  slides them when a range is taken) so fastmem applies. This is the main
  expected speed gain.
- **SVC handlers:** keep the syscall, Mach-trap and darlingserver RPC
  handling and the `0x82`–`0x8a` host calls, registered as SVC handlers on
  the new core.
- **Restructuring:** split the 4,800-line file along the way: syscalls,
  Mach traps, threads/fork, kqueue, X11/GL/fonts host calls.
- **Measure:** time a few workloads before and after (VLC playback, Sublime
  startup, a CPU-bound command-line tool). The phase is worth it only if
  fastmem makes a clear difference, which it usually does for memory-heavy
  code.
- **Check first:** whether the fork's threads, signal delivery and
  fork/exec rely on the non-identity mapping anywhere.

### Phase 3: native leaf functions inside Darling

The fork's libm, GL and X11 host calls are boxARM's thunk idea, written by
hand. Generalize them:

- **Stubs:** a function in one of Darling's arm64 libraries becomes a `svc`
  stub; the host side uses boxARM's signature-driven marshaller.
- **Generated tables:** the thunk generator (`tools/gen-thunks.py`)
  produces both the arm64 stub file and the host table from a manifest,
  instead of a hand-written `svc` per function.
- **Candidates, hottest first:**
  - string and memory functions (`memcpy`, `memmove`, `memset`, `strlen`
    and friends);
  - zlib, bzip2 and libcompression;
  - libm, replacing the hand-made `0x84` path;
  - image codecs in ImageIO;
  - Cocotron/Onyx2D's rasterizer inner loops.
- **The limit:** only C functions whose arguments are plain values and
  pointers to plain memory can go native. Anything handing Objective-C or
  CoreFoundation objects across stays emulated, because there is a single
  objc4 in the process.

### Phase 4: what standalone boxARM keeps

- **Standalone boxARM stays the lightweight path** for command-line tools
  that need only libSystem, libobjc, zlib and GCD (bash, pigz and similar),
  with no Darling install.
- **GUI and Foundation apps (VLC, Sublime) go through Darling with
  `libboxarm-cpu`.** Porting Darling's Foundation or AppKit into standalone
  boxARM is not recommended: they expect Mach IPC (cfprefsd, launchd,
  notifyd) and objc4's internals, which boxARM's native runtime does not
  provide.
- **Optional later experiment:** load Darling's arm64 objc4 and Foundation
  inside standalone boxARM, emulated, with libSystem still native. That
  needs `_dyld_objc_notify_register` in boxARM's loader and enough Mach
  messaging to satisfy CoreFoundation, and could give command-line tools
  that use Foundation without a full Darling.

### Phase 5: shared tests

- **Regression suite:** boxARM's guest test programs (libc, POSIX, signals,
  threads, dispatch, Objective-C) run under Darling + `libboxarm-cpu` as an
  arm64 conformance suite. The fork has no arm64 tests today.
- **App smoke tests:** a few app-level checks in the fork, such as VLC
  transcoding with `--sout` and a scripted Sublime start.

## Unknowns to settle early

- **Building the fork at all:** it needs the 149 submodules (several GB),
  `tools/firox-patches apply`, Fedora build dependencies and darlingserver.
- **The fork's real speed today,** and how much of it is memory-callback
  overhead (Phase 2's payoff) versus emulated system code (Phase 3's
  payoff).
- **Address-space layout:** whether everything the fork maps (commpage,
  shared region, mldr itself) fits an identity map without collisions.

## First steps

1. Decide boxARM's license (Phase 0).
2. Build the fork and get a baseline on a simple arm64 command-line program
   and on one GUI app.
3. Prototype Phase 2's identity mapping on that program to confirm the
   fastmem gain before committing to the full port.

## Implementation status (2026-12-03)

BoxArm is GPLv3. Darling's ARM64 loader builds against the pinned
`libboxarm-cpu` and its Dynarmic. The loader uses identity-mapped guest memory,
shared CPU state, and generated native math and memory thunks. The shared
Linux-to-Darwin errno converter is used by the loader's read and write paths.
The Darwin POSIX path supports single-threaded fork and exec, and can launch
Mach-O and ELF binaries via `posix_spawn`. Script execution and some spawn
attributes still need support.

Darling's ARM64 libdispatch uses its internal pthread pool. The loader reports
CPU availability from host affinity, translates `FIONREAD`, and skips the
Darling server child check-in wait when fork failed. Signal syscall handling
covers thread-directed sends, masks and pending queries, suspension, interval
timers, thread teardown, and default and ignored dispositions.

- All 24 standalone BoxArm tests passed after the dispatch API fixes. The
  standalone dispatch test also passed after the subsequent fork fixture change.
- Darling passed 8 of 10 shared tests, covering native libm, libc, POSIX, threads,
  Objective-C runtime, and ARC. The signals and dispatch tests still fail.
- The dispatch suite reaches its main queue checks. Multithreaded fork remains
  unsupported. The signal source drops process-directed signals when only the
  kqueue thread blocks them. A diagnostic run with an inherited blocked
  `SIGUSR1` mask delivered the event. Guest handler delivery and context
  restoration still need implementation. (Both addressed in the 2026-12-04 findings
  below, not yet verified under Darling.)
- VLC gets past the earlier nonblocking-read errno abort and writes PCM data,
  then times out before finalizing the WAV. Sublime crashes before opening a
  window. Both app smoke tests remain open.
- An earlier run measured about 0.335 s with memory callbacks and 0.331 s with
  fastmem, with matching checksums. This predates the guest code reader changes.

The Darling integration changes were committed as `9b918f5` on Darling's
`main`, pinning BoxArm at `4ca05cb`. This BoxArm branch contains the shared
CPU, ABI, and guest test changes. Later changes are in the 2026-12-04
findings below.

To reproduce the checks from configured build trees, run
`ctest --test-dir <boxarm-build> -LE darling --output-on-failure` for standalone
and `ctest --test-dir <boxarm-build> -L darling --output-on-failure` against an
installed Darling with the ARM64 loader and libraries. Darling's
`tools/arm64-app-smoke.sh` takes the ARM64 VLC and Sublime executables and
requires an X display.

## Findings and changes (2026-12-04)

### Where things stand

| | State |
|---|---|
| BoxArm branch `claude/gracious-gauss-7ajywm` | pushed; 26 standalone tests pass (`ctest -LE darling`) |
| Darling commit `d79f9ace` (guest signals, kqueue signal watches, BoxArm pin `4c3e18c`) | **local only**: committed on a local `claude/gracious-gauss-7ajywm` branch of the Darling checkout and exported with `git format-patch`; not pushed, because the session had no write access to `firox-darling-clean` |
| Under a Darling build | **not run.** A full Darling build (150 submodules, the arm64 userland) was not practical in the session, so nothing below has been checked against installed Darling, the shared conformance tests, VLC or Sublime |

### BoxArm fixes

- **Use-after-return in `dispatch_sync` to the main queue** (`8f167a7`,
  standalone `src/thunks/dispatch.cpp`). The waiting thread set `done`,
  notified and returned, destroying its stack `SyncWait` while the main
  thread was still inside `cv.wait` and had to re-lock that mutex. gdb
  showed the main thread blocked forever on a garbage mutex inside another
  thread's stack, which hung the standalone `dispatch` test (ctest has no
  default timeout, so the whole run stalled). `SyncWait` is now a
  `shared_ptr` held by both sides. The dispatch, ARC and threads tests then
  passed 30 repeats each.
- **XPACD was not emulated** (`d716301`). The XPAC check, taken from the
  fork, used `(insn & 0xffffffc0) == 0xdac143c0`: that matches XPACI but not
  XPACD (`0xdac147e0 | Rd`), and accepts unallocated encodings with
  Rn != 31. It now matches `XPAC<I|D> Xd` exactly
  (`(insn & 0xfffffbe0) == 0xdac143e0`).
- **Fallback runs.** Dynarmic passes `InterpreterFallback` a run of
  consecutive undecodable instructions (LDADD followed by CASAL arrives as
  one call with `num_instructions == 2`). This was fixed on the branch
  before this session; the new C API test covers it.
- **`tests/host/cpu_capi.c`** (`d716301`) drives `libboxarm-cpu` through
  `boxarm-cpu.h` alone with hand-assembled code: SVCs, one fallback run of
  LDADD + CASAL + XPACI + XPACD, a nested call via
  `boxarm_cpu_prepare_guest_call`, vector/FPSR/FPCR access and a
  cross-thread interrupt.
- **`Cpu::set_fpcr` / `boxarm_cpu_set_fpcr`** (`4c3e18c`), for `sigreturn`.

### Why the Darling signals and dispatch tests failed

- **Signals.** The loader's `sigaction` returned `ENOTSUP` for any guest
  handler (only `SIG_DFL`/`SIG_IGN` were accepted), and `sigaltstack` and
  `sigreturn` were unimplemented, so no guest handler could ever run.
- **Dispatch signal sources.** The guest's libkqueue implements
  EVFILT_SIGNAL with `signalfd` and blocks the signal only in the calling
  (kqueue) thread. A process-directed signal is then delivered to some other
  thread that does not block it, where the host disposition applies: lost
  under `SIG_IGN` (the usual libdispatch pattern), fatal under `SIG_DFL`.
  macOS records every attempt to send a watched signal whatever its
  disposition or mask. This matches the earlier observation that an
  inherited blocked `SIGUSR1` mask made the event arrive.
- **Not covered:** the dispatch suite's fork case. Multithreaded fork is
  still unsupported.

### Guest signal delivery in the loader (Darling `d79f9ace`)

New `src/startup/mldr/arm64-jit-signals.{h,cpp}`, which depends only on
the BoxArm CPU and libc:

- **Delivery as XNU does it on arm64.** A host handler only records the
  signal and calls `Cpu::interrupt()`. At the next block boundary the
  interrupt hook pushes a Darwin siginfo (104 bytes), ucontext (56) and
  `mcontext64` (816) onto the guest stack, below the 128-byte red zone, or
  onto the alternate stack. It then enters the trampoline the guest passed
  to `__sigaction` with x0 = handler, x1 = style (`UC_FLAVOR` with
  `SA_SIGINFO`, else `UC_TRAD`), x2 = signal, x3 = siginfo, x4 = ucontext.
  arm64 uses libplatform's generic `_sigtramp`, which calls the handler and
  then `__sigreturn(uctx, UC_FLAVOR, token)`.
- **`sigreturn` (184)** restores x0–x30, SP, PC, NZCV, v0–v31, FPSR, FPCR
  and the signal mask from the ucontext and writes no syscall result, so
  handlers can edit the context or leave through `siglongjmp`.
  `sigreturn(NULL, UC_SET/RESET_ALT_STACK)` from `_sigunaltstack` succeeds.
  No nested CPU is involved.
- **Covered:** `SA_SIGINFO`, `SA_ONSTACK`, `SA_NODEFER`, `SA_RESETHAND`,
  `SA_RESTART` (passed to the host). `sigaltstack` (53) is per thread, and
  "on the stack" is derived from SP. `sigsuspend` runs the handler under the
  suspend mask and puts the pre-suspend mask in the frame's `uc_sigmask`, as
  XNU does; a signal already caught and waiting makes it return at once.
  Unblocking a pending signal with `sigprocmask`/`pthread_sigmask` delivers
  it as the syscall returns, and `sigpending` includes caught, undelivered
  signals. Several pending signals nest frames as on the kernel.
- **Threads without a guest CPU.** A signal caught on such a thread (a
  native library's, say) goes to a process-wide pending set. Every guest
  CPU registered for its run (`arm64_signals::ThreadScope`) is interrupted,
  and the first thread whose mask lets the signal through takes it.
- **Fault signals** (`SIGSEGV`, `SIGBUS`, `SIGILL`, `SIGFPE`, `SIGTRAP`):
  guest dispositions are recorded but not installed on the host, because
  Dynarmic's fastmem owns the host `SIGSEGV` handler.
- **EVFILT_SIGNAL.** `ARM64_KQ_SIGNALFD` now returns a *watch*: a pipe
  yielding `signalfd_siginfo` records (Linux numbering, as signalfd). While
  a signal is watched the host handler stays installed even under the
  guest's `SIG_DFL`/`SIG_IGN`: it writes a record to each watch, then the
  guest's disposition applies. A helper thread that blocks every signal
  drains a real signalfd for the watched signals, so a process-directed
  signal that every guest thread blocks is still recorded, and it stays
  pending for the guest. `ARM64_KQ_CLOSE` closes watches. libkqueue reads
  one record per event and reports `data = 1`, so one record per signal
  gives one event per signal (closer to macOS than signalfd's coalescing).
- **Smaller changes:** the sampler (`DARLING_ARM64_SAMPLE`) now sets a flag
  instead of replacing the interrupt hook. The `guest_signals` table and
  mask helpers moved from `arm64-jit-internal.h` to `arm64-jit-signals.h`.

### How it was tested

- **`tools/arm64-signal-test`** (new, in the Darling tree) runs a
  freestanding arm64 guest, built with clang and linked flat at 0, against
  the module and the pinned BoxArm CPU, without Darling or darlingserver.
  It has its own copy of `_sigtramp`, and a driver answers the guest's
  syscalls the way the loader does. 35 checks:
  - self-sent signals: registers and FP state survive the handler;
  - blocked signals stay pending and run when unblocked;
  - a signal raised inside a handler runs inside it;
  - the handler's mask, and its restoration afterwards;
  - `SA_RESETHAND`;
  - `SA_ONSTACK` on an alternate stack;
  - a signal caught by a thread without a guest CPU;
  - interrupting a busy loop with no syscalls;
  - `sigsuspend`, both waiting and with a signal already caught;
  - watches under `SIG_IGN`, blocked process-directed signals, a watch
    beside a real handler, and closing a watch;
  - a handler that edits the ucontext to resume elsewhere.

  All 35 pass on every one of 100 runs, both with fastmem and with
  `BOXARM_NO_FASTMEM=1`. To run it:

  ```sh
  cmake -S tools/arm64-signal-test -B build-signal-test
  cmake --build build-signal-test
  ctest --test-dir build-signal-test --output-on-failure
  ```

- **Compile check:** every arm64 loader source except the X11 one compiles
  (`-Wall -Wextra`, no new warnings) against darlingserver headers made with
  its `generate-rpc-wrappers.py`. The X11 file needs EGL and libtiff
  headers that were not available; it does not use the signal code.

### Known limits

- A handler for a signal that arrives during a blocking host syscall with
  `SA_RESTART` runs only once that syscall returns (the host restarts it).
  Without `SA_RESTART` the syscall returns `EINTR` first, as on macOS.
  Emulating restarts in the loader would mean host calls made inside
  darlingserver RPCs could see `EINTR`, which they do not all handle.
- Guest handlers for fault signals do not run. That needs BoxArm's fault
  hook (currently `std::function<void()>`, called just before exiting) to
  be able to redirect the guest to a signal frame.
- A watched signal the guest ignores can still make a non-restartable host
  call (`epoll_wait`, `sigsuspend`) return `EINTR`.
- A forked child has no signalfd helper thread, so there EVFILT_SIGNAL sees
  only signals that reach an unblocked thread.
- Signal numbers 7 (`SIGEMT`) and 29 (`SIGINFO`), which do not exist on
  Linux, are accepted and recorded but never arrive.

### Next steps

1. Apply the exported patch to Darling (`git am`), update the BoxArm
   submodule to `4c3e18c` or later, rebuild Darling with the ARM64 options
   and install.
2. Run `ctest --test-dir <boxarm-build> -L darling --output-on-failure`; the
   signals and dispatch tests are the ones expected to change.
3. Run `tools/arm64-app-smoke.sh` for VLC (still hanging before the WAV
   finalize?) and Sublime (still crashing before a window?). If Sublime
   installs crash handlers for `SIGSEGV`/`SIGBUS`, add redirecting fault
   delivery (see Known limits).
4. Consider a default ctest timeout in BoxArm so a hang fails one test
   instead of stalling the run.
