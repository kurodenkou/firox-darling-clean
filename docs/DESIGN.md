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

## Implementation notes (Milestone 2)

- **Native target.** Darling is not part of this environment, so thunks call
  the host's glibc and translate the Darwin ABI themselves. The thunk layer
  (stubs, marshalling, callbacks) does not care what it calls; pointing it at
  Darling's x86_64 libSystem later replaces the translation code, not the
  mechanism.
- **Binding.** The loader walks chained fixups or classic bind/lazy-bind
  opcodes and asks a resolver for each import. Lazy binds are resolved at
  load time, so `dyld_stub_binder` is never reached. Weak binds (coalescing
  across images) are skipped. Unknown imports get a stub that stops with the
  symbol's name when called, as Box64 does; loading never fails on them.
- **Stubs.** `svc #0xb0a; ret` per import, 8 bytes each, in one area; the
  stub index comes from the PC. x30 is untouched, so the stub's `ret` returns
  to the caller, and handlers that change registers (longjmp) just set them.
- **Signatures.** Box64-style strings (`"i:pV"` = int printf(ptr, ...)).
  Integer and FP arguments are classified separately (both ABIs do this), so
  order within each class carries over. The native call goes through a
  variadic prototype with 6 integer + 8 FP register arguments + 10 stack
  integers, so the compiler sets `%al` for variadic natives like printf.
- **printf/scanf.** The format is parsed to learn each argument's class;
  Apple passes all variadic arguments in 8-byte stack slots and `va_list` is
  a plain pointer to them, so `v*printf` reuses the same path and calls the
  non-`v` native. `long double` is 64-bit on Apple arm64: printf drops `L`,
  scanf turns `%Lf` into `%lf`. More than 8 FP arguments in one call is not
  supported yet.
- **errno.** The guest sees a thread-local Darwin errno (`__error()`); each
  thunk call loads it into host errno (translated) and stores it back only if
  the native call changed it.
- **Callbacks.** `call_guest()` runs guest code on a second Dynarmic instance
  per nesting depth (Dynarmic's `Run` is not re-entrant), with SP below the
  caller's frame and LR at a stub that halts that instance.
- **main() returning** goes through a trampoline that runs the guest's
  atexit handlers before exiting, as dyld's `start` does via `exit()`.
- **Tests** build Mach-O programs on Linux against a mini SDK whose layouts
  were checked against Apple's open-source Libc/xnu headers, and link them
  against a `libSystem.tbd` generated from the thunk table, so they carry the
  same load commands and binds as programs built with Apple's SDK.

## Implementation notes (Homebrew bash)

- **Multiple images.** The executable keeps its preferred address. Each
  dylib gets one reservation for its whole span and its segments are mapped
  inside it, so the slide is one number. Chained `DYLD_CHAINED_PTR_64`
  targets are vmaddrs (add the slide); `_64_OFFSET` targets are offsets (add
  the header). Classic images run their rebase opcodes when slid. Every
  image is mapped before any is bound, so binding can look at all export
  tries; initializers then run dependencies-first, via `call_guest`.
- **Native or emulated** is decided by install name: libSystem,
  `/usr/lib/system/*`, libiconv and CoreFoundation/Foundation are native
  thunks. Anything else is looked for as an arm64 file, and other `/usr/lib`
  or `/System` names fall back to thunks (unknown functions trap with their
  name). The thunk namespace is flat; per-library namespaces come with
  Darling's frameworks.
- **FILE facades.** Darwin inlines `__sputc`/`__sgetc`; a facade with `_r`
  and `_w` pinned at 0 forces every inline access through `__swbuf`/`__srget`
  without needing to share buffers with glibc. Thunks taking a `FILE*` use
  the `F` signature letter.
- **Signals** never run guest code in host signal context. The host handler
  sets a pending bit and calls Dynarmic's `HaltExecution` on the running Cpu
  (async-signal-safe: an atomic OR); `Run` returns at the next block, or
  after the current svc callback. The Cpu's interrupt hook then calls the
  guest handler on a nested Cpu, so the interrupted state is untouched and
  resuming is just `Run` again. A siglongjmp whose target SP lies above the
  nested Cpu's entry SP is recorded, the nested Cpu halts, and the outer Cpu
  applies the jump. Signals for faults (SEGV, BUS, ILL, FPE, TRAP) are left
  to boxARM/Dynarmic.
- **exec** goes back through `/proc/self/exe --argv0 <name> -- <program>`,
  passing on `--homebrew-prefix` and `-L`, because the kernel cannot exec
  Mach-O. `fork` needs nothing: the whole emulator forks.
- **Fastmem.** Dynarmic's `fastmem_pointer = 0` over a 64-bit space is exact
  for an identity map; faults fall back to the callbacks (and that block is
  recompiled without fastmem).

## Implementation notes (threads)

- **One host thread per guest thread**, each with its own Dynarmic `Jit`
  (its own code cache; translations are not shared). `pthread_t` points at
  a host-side record whose first 2 KiB are the thread's Darwin TSD block
  (`TPIDRRO_EL0`, slot 0 = self). Guest stacks are `mmap`ed with a guard
  page (512 KiB default, as on Darwin) unless the caller supplies one; the
  host thread has its own 8 MiB stack for thunks and nested callbacks.
  The start routine returns into the `pthread_exit` thunk.
- **Callback CPUs are per host thread** (`thread_local` in `Process`).
  `pthread_exit` sets `GuestThread::exiting` and halts the current Cpu;
  `call_guest` then returns at once on that thread, halting its caller, so
  the exit unwinds through native frames (qsort, signal delivery) without
  C++ exceptions crossing JIT code.
- **Atomics.** Dynarmic leaves ARMv8.1 LSE (CAS/CASP/LD<op>/SWP), LDAPR and
  LDAPUR/STLUR undecoded; such an instruction ends its block with
  `Term::Interpret`, which calls `InterpreterFallback` with the guest state
  synced. `emulate_extension()` performs it with a sequentially consistent
  host atomic and advances PC. All Jits share one `ExclusiveMonitor`
  (processor ids come from a pool), which LDXR/STXR require.
- **Code invalidation** (mmap/mprotect/munmap over code) reaches every Cpu
  through a registry. A Cpu owned by another thread queues the range and is
  interrupted (`HaltExecution`); it applies the range before re-entering
  `Run`, since `InvalidateCacheRange` is not thread-safe.
- **Synchronization objects** keep glibc objects inside Darwin's (a mutex
  in the 56-byte opaque area; a condition variable, too big for Darwin's 40
  bytes, behind a pointer). Static initializers are turned into real
  objects on first use under one global lock. `os_unfair_lock` and
  `__ulock_*` are futexes on the guest word.
- **Thread-local variables.** The loader records each image's thread-local
  template (`S_THREAD_LOCAL_REGULAR`/`ZEROFILL` sections) and its
  descriptors (`S_THREAD_LOCAL_VARIABLES`: `{thunk, key, offset}`). At
  startup every such image gets a key written into its descriptors; the
  thunk is bound to `__tlv_bootstrap`, which returns the calling thread's
  copy of the template (allocated on first use) plus the offset, changing
  only x0 as compiled code expects.
- **Exit.** `exit()` on any thread runs atexit handlers and ends the
  process (`_exit` while other threads run, so host static destructors do
  not race them). When the main thread calls `pthread_exit`, the process
  waits for the other threads and then exits 0, as on Darwin.

## Implementation notes (Grand Central Dispatch)

- **Blocks.** `_Block_copy` follows libclosure: a stack block is copied by
  its descriptor's size, gets `BLOCK_NEEDS_FREE` and a reference count, and
  its guest copy helper runs via `call_guest`; `__block` variables (24-byte
  byref header) move to the heap on first copy and the stack copy's
  `forwarding` is pointed at them. Captured objects are not retained
  (there is no Objective-C runtime).
- **libdispatch is native**, not emulated: Apple's libdispatch relies on
  kernel workqueues and kevent, which Linux lacks, and its objects never
  need to be shared with native code. Guest-visible objects are host
  pointers carrying a magic word; the main queue, the concurrent-queue
  attribute and the source types are data cells, because the headers take
  their addresses (`&_dispatch_main_q`).
- **Workers** are host threads set up as guest threads with
  `start_guest_worker` (guest stack, TSD, a Cpu used only as the base for
  `call_guest`) and asynchronous signals blocked, as GCD's are. The pool
  grows to the CPU count as work queues up; a watchdog adds threads past it
  (up to 255) when work waits, nobody is idle and nothing completed for
  50 ms, which is how GCD avoids deadlock when blocks wait on each other.
- **Queues.** A private queue is a FIFO plus a running count and a barrier
  flag; a serial queue treats every item as a barrier. Items of a queue
  whose target is a private queue are submitted to the target as items, so
  targets serialize. `dispatch_sync` enqueues a marker; when the queue lets
  the marker through, the waiting thread runs the block itself.
- **Main queue.** `dispatch_main` drains it forever on the main thread,
  waking every 50 ms to deliver pending guest signals (the main thread is
  inside a thunk, so the usual block-boundary delivery cannot happen).
- **Time.** `dispatch_time_t` uses Darwin's encoding: mach ticks of the same
  24 MHz clock `mach_absolute_time` reports, negated nanoseconds with bits
  63 and 62 set for wall time, bit 63 for continuous time.
- **Sources.** Timers share one timer thread (missed intervals add to the
  data count). Read/write sources register a `dup` of the descriptor
  one-shot in one epoll thread and re-arm after the handler; process-exit
  sources use a pidfd. Signal sources keep a host handler installed even
  when the guest ignores the signal, and are fired from `deliver_signals`;
  with `SIG_DFL` the default action still happens. Event handlers of one
  source never overlap.

## Implementation notes (thunk generator)

- **Input.** A manifest (`src/thunks/libsystem.thunks`) names each guest
  symbol, optionally the host function it binds to, and optionally an
  explicit signature; `@include` lines name the glibc headers to read.
  The generator emits `libsystem_generated.c`, the table the generic
  marshaller walks, and is checked by a test rather than run at build
  time, so building boxARM needs no Python or AST tooling.
- **Prototypes come from clang** (`-Xclang -ast-dump=json`), not from a
  hand-rolled C parser: typedef chains, attributes and macros are already
  resolved. Types map to the marshaller's letters; FILE pointers become
  `F` so the Darwin FILE facade is translated.
- **Two views of one function.** The host view (glibc, x86_64) decides
  whether generic marshalling is possible at all: variadics, `va_list`,
  function pointers, structs by value and `long double` need an explicit
  signature or a hand-written thunk. The guest view (mini SDK, built for
  `arm64-apple-macos11`) wins on integer width and signedness, since the
  guest caller laid out the registers (`setbuffer`'s size is an int on
  Darwin). A pointer on one side and an integer on the other is an error:
  that is how `wctype`/`wctrans`, whose Darwin types are integers, were
  found to truncate glibc's pointers.
- **Coverage** of the guest cross-check grows with the mini SDK: functions
  it does not declare keep the host signature.

## Implementation notes (Objective-C)

- **Native runtime, guest metadata.** There is no libobjc on the host, so
  boxARM implements one (`objc.cpp`) against Apple's arm64 layouts:
  `class_t`, `class_ro_t`, big and relative method lists, ivar, property
  and protocol lists, `category_t`. The guest's structures are read in
  place (identity map). Host-side `Cls` records hold what objc4 keeps in
  `class_rw_t` and the method cache; a class's `cache` word points at its
  `Cls`, since only `objc_msgSend` reads that word on Darwin.
- **Image mapping** runs once all images are loaded and bound:
  `__objc_selrefs` are rewritten to unique selectors (C strings, the image's
  own where it is first), protocols are canonicalized by name (their `isa`
  set to `Protocol`), every class in `__objc_classlist` is realized
  (superclass and metaclass first; ivars slid when the superclass grew),
  then categories are attached. Writes into read-only segments
  (`__DATA_CONST` with chained fixups) briefly unprotect the page.
  `+load` follows per image (`__objc_nlclslist` superclass-first, then
  `__objc_nlcatlist`), before that image's initializers.
- **objc_msgSend** is a thunk whose handler resolves the IMP (initializing
  the class, trying `+resolveInstanceMethod:` and
  `forwardingTargetForSelector:` on a miss) and sets the guest PC to it.
  It reads x0/x1 and changes nothing else, so every signature works:
  floats, HFAs, `x8` indirect results, stack arguments. Caches are per
  class, under one reader/writer lock; any method change flushes them.
- **Native classes** are class pairs the runtime allocates, exported to
  the binder as data symbols that resolve to those objects
  (`DataDef::address`: `_OBJC_CLASS_$_NSObject`, the `_NSConcrete*Block`
  isas, `__CFConstantStringClassReference`). Their methods are stubs made
  with `ThunkManager::make_stub`; native code that sends a message runs the
  IMP with `call_guest`, so guest overrides are honoured.
- **Reference counts** live in a sharded side table holding only objects
  whose count is not 1 or that have weak references, associated objects or
  are deallocating (the isa stays a plain pointer). Classes whose
  `retain`/`release`/`autorelease` resolve to anything but NSObject's get
  real messages. Deallocation runs `-dealloc`; NSObject's runs
  `.cxx_destruct` up the chain, removes associated objects and zeroes weak
  references while the object is still marked deallocating (so
  `objc_loadWeakRetained` cannot revive it), then frees it.
- **Return-value handoff**, as on Apple arm64: `objc_autoreleaseReturnValue`
  checks for the `mov x29, x29` marker at the return address and, if the
  caller will call `objc_retainAutoreleasedReturnValue`, passes the +1
  reference through a thread-local instead of the pool.
  `objc_getProperty` does the same, since synthesized getters tail-call it.
- **Exceptions** are not caught: `objc_exception_throw` prints the
  exception's name and reason and aborts; the personality routine and
  `_Unwind_Resume` are fatal stubs.

