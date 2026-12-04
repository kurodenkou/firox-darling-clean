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
  restoration still need implementation.
- VLC gets past the earlier nonblocking-read errno abort and writes PCM data,
  then times out before finalizing the WAV. Sublime crashes before opening a
  window. Both app smoke tests remain open.
- An earlier run measured about 0.335 s with memory callbacks and 0.331 s with
  fastmem, with matching checksums. This predates the guest code reader changes.

The Darling checkout (`firox-darling-clean`) contains local integration changes
and a staged BoxArm submodule pin at `4ca05cb`. This BoxArm branch contains
the shared CPU, ABI, and guest test changes. The Darling worktree changes still
need to be committed in the Darling repository.

To reproduce the checks from configured build trees, run
`ctest --test-dir <boxarm-build> -LE darling --output-on-failure` for standalone
and `ctest --test-dir <boxarm-build> -L darling --output-on-failure` against an
installed Darling with the ARM64 loader and libraries. Darling's
`tools/arm64-app-smoke.sh` takes the ARM64 VLC and Sublime executables and
requires an X display.

## Guest signal delivery (2026-12-04)

The loader returned `ENOTSUP` for any guest `sigaction` with a handler,
which is why the shared signals test failed and why the dispatch signal
source lost signals. Darling commit `d79f9ace` on branch
`claude/gracious-gauss-7ajywm` (exported as a patch; it is not pushed)
adds `src/startup/mldr/arm64-jit-signals.{h,cpp}`:

- **Delivery as XNU does it on arm64.** A host handler only records the
  signal and calls `Cpu::interrupt()`. At the next block boundary the
  interrupt hook pushes a Darwin siginfo, ucontext and `mcontext64` (816
  bytes) onto the guest stack, or the alternate stack, and enters the
  trampoline the guest passed to `__sigaction` (libplatform's generic
  `_sigtramp`). `sigreturn` (184) restores all registers, NEON/FP state
  and the mask from the ucontext, so `siglongjmp` and context edits work.
  No nested CPU is involved.
- **Covered:** `SA_SIGINFO`, `SA_ONSTACK`, `SA_NODEFER`, `SA_RESETHAND`,
  `SA_RESTART`; `sigaltstack` (53); `sigsuspend` runs the handler under the
  suspend mask and restores the original on `sigreturn`; unblocking a
  pending signal delivers it as the syscall returns; `sigpending` includes
  caught, undelivered signals; signals caught on a host thread without a
  guest CPU (a native library's) are taken by a guest thread that does not
  block them.
- **EVFILT_SIGNAL.** `ARM64_KQ_SIGNALFD` returns a pipe of
  `signalfd_siginfo` records. While a signal is watched the host handler
  stays installed whatever the guest's disposition and writes a record per
  watch; a helper thread blocking every signal drains a real signalfd for
  signals that every thread blocks. This replaces the plain signalfd, which
  missed signals that reached a thread not blocking them (dropped under
  `SIG_IGN`, fatal under `SIG_DFL`).
- **BoxArm:** `Cpu::set_fpcr` / `boxarm_cpu_set_fpcr` (4c3e18c), and the
  Darling pin moves to that commit.

`tools/arm64-signal-test` in the Darling tree runs a freestanding arm64
guest against the module and the pinned BoxArm CPU, without Darling: 35
checks covering the cases above, stable over 100 runs, with fastmem and
with `BOXARM_NO_FASTMEM=1`. The loader's arm64 sources were syntax-checked
against generated darlingserver headers (all but the X11 file, which needs
EGL and libtiff headers). **The change has not run under a Darling
build**: the shared signals and dispatch tests, and VLC and Sublime, still
need checking there.

Known limits:

- A handler for a signal that arrives during a blocking host syscall
  with `SA_RESTART` runs only when that syscall returns (the host restarts
  it). Without `SA_RESTART` the syscall returns `EINTR` first, as on macOS.
- Guest handlers for fault signals (`SIGSEGV`, `SIGBUS`, `SIGILL`, `SIGFPE`,
  `SIGTRAP`) are recorded but not run: Dynarmic's fastmem owns the host
  `SIGSEGV` handler, and BoxArm's fault hook only reports. Delivering them
  needs a fault hook that can redirect the guest.
- A watched signal the guest ignores can still make a non-restartable host
  call (`epoll_wait`, `sigsuspend`) return `EINTR`.
- A forked child has no signalfd helper thread, so there EVFILT_SIGNAL sees
  only signals that reach an unblocked thread.
