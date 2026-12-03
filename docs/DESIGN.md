# boxARM — design brief

## Goal
Run arm64-only macOS binaries on x86_64 Linux as part of Firox, the way
Box64 + Wine runs x86 Windows apps on ARM Linux.

- Darling = OS layer (Mach/BSD syscalls, dyld, libSystem, frameworks) — the "Wine"
- boxARM  = CPU layer (arm64 → x86_64 translation) — the "Box64/Rosetta"

## Architecture
1. Load the arm64 Mach-O (or arm64 slice of a universal binary).
2. Run the app's own code under Dynarmic (A64 JIT, user-mode only).
3. Box64-style "wrapped libs": calls into system libraries are thunked to
   Darling's native x86_64 libSystem/CoreFoundation/etc. instead of being
   emulated. Native library code = speed.
4. Mach traps / BSD syscalls arrive via `svc #0x80` (number in x16) →
   Dynarmic CallSVC callback → route into Darling's syscall layer /
   darlingserver.

## Milestones
1. Static arm64 "hello world": loader + Dynarmic + svc #0x80 → syscall stubs.
   Proves loader, trap, and register plumbing.
2. arm64 CLI tool using only libSystem: ~200 thunked libc + Mach functions.
3. Thunk generator driven by headers (not hand-written wrappers).
4. Objective-C bridging (objc_msgSend, blocks, callbacks, subclassing).

## Known hard parts
- Bidirectional crossings: native code calling back into emulated code
  (callbacks, blocks, delegates, ObjC subclasses of native classes).
- Swift ABI is harder to auto-wrap than C.
- Apple arm64 ABI quirks: variadic args on the stack; struct passing
  differs from x86_64 SysV — every thunk must marshal correctly.
- arm64e PAC instructions (likely treat as NOPs / strip).
- TLS via TPIDRRO_EL0; x18 is platform-reserved; commpage layout.
- Dynarmic was built for console emulators: threading, signal delivery,
  self-modifying / W^X JIT code need work.
- Upstream merryhime/dynarmic is archived → maintain our own fork
  (forks exist: yuzu-mirror, Eden).
- Scale: macOS frameworks expose tens of thousands of symbols.

## Why it matters
Darling runs the x86_64 slice of universal binaries today. As Apple winds
down Rosetta, arm64-only apps will grow; boxARM is the fast path for
those on x86 hosts.

## Alternatives considered
- xnulinux (AFK-surf/xnulinux): real XNU as a Linux kernel module
  (xnu.ko + fki.ko). Native speed, full macOS userland — but needs an arm64
  host with PAC (Apple Silicon in an arm64 Linux VM via krunkit/tart works).
  Can't help on x86.
- Dynarmic can't host xnulinux on x86: no EL1, MMU, system registers,
  PAC, or devices — that's rebuilding QEMU.
- QEMU system emulation on x86 works but is slow; if used, prefer
  `-cpu max,pauth-impdef=on -accel tcg,thread=multi`.

---

## Implementation notes (Milestone 1)

These record decisions made while building, so later milestones know what
was simplified on purpose.

- **Identity mapping.** Guest virtual addresses equal host virtual
  addresses (as in Box64). Segments are mapped at their `vmaddr` with
  `MAP_FIXED_NOREPLACE`; guest `mmap` returns host pointers the guest can
  use directly. This is what makes native thunks (Milestone 2) cheap:
  pointers cross the boundary unchanged.
- **No slide yet.** PIE executables are loaded at their preferred address
  (normally `0x100000000`), so no rebase is needed. Binaries with imports or
  chained-fixup binds are rejected until Milestone 2 brings dyld-style
  binding to thunks.
- **`__PAGEZERO`** is not mapped: leaving the low 4 GiB unmapped gives the
  same fault-on-NULL behaviour.
- **Entry.** `LC_MAIN` executables get `main(argc, argv, envp, apple)` in
  x0–x3 with LR pointing at a trampoline (`mov x16,#1; svc #0x80`), so
  returning from `main` calls `exit`, as dyld does. `LC_UNIXTHREAD`
  executables start at the thread-state PC with SP at `argc` (kernel layout).
- **Memory access** goes through Dynarmic's callbacks with direct host
  dereference. Fastmem (host page faults instead of callbacks) is a later
  speed-up.
- **Syscalls.** `svc #0x80` → `CallSVC` → `SyscallBackend`. x16 > 0 is a
  BSD syscall (errors: carry flag set, x0 = Darwin errno), x16 < 0 is a Mach
  trap (returns `kern_return_t`), x16 == 0 is `syscall()` (number in x0).
  The only backend today, `LinuxBackend`, translates a handful of BSD calls
  to Linux directly and stubs the Mach self-port traps. A Darling backend
  (darlingserver / Darling's Mach emulation) slots in behind the same
  interface.
- **TLS.** `TPIDRRO_EL0` points at a zeroed per-thread TSD block; `x18` is
  left alone.
- **Dynarmic** is pinned as a submodule from `yuzu-mirror/dynarmic`; switch
  the URL to a Firox-owned fork once patches are needed.
- **Not done yet:** commpage, arm64e (non-hint PAC instructions), signals,
  threads, `stat`-family struct translation.
