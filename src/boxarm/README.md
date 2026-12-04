# boxARM

Run arm64-only macOS binaries on x86_64 Linux, as the CPU layer of Firox.
Darling is the OS layer (the "Wine"); boxARM translates arm64 to x86_64 with
[Dynarmic](https://github.com/yuzu-mirror/dynarmic) (the "Box64/Rosetta").
See [docs/DESIGN.md](docs/DESIGN.md) for the design and milestones.

## Status: Homebrew's arm64 bash runs

Homebrew's arm64 bash 5.3 bottle runs under boxARM, with its arm64 dylibs
(readline, history, ncursesw, libintl) emulated too. That covers both
`bash -c`/scripts and interactive use: readline editing, history, tab
completion, Ctrl-C, Ctrl-Z/`fg` job control, traps, pipes, command
substitution, and running both Linux programs and other arm64 Mach-O
programs. (`$MACHTYPE` says `aarch64-apple-darwin24.6.0`.)

```bash
tools/fetch-bottles.py ~/arm64-brew bash pigz   # arm64_sequoia bottles + deps, SHA-256 checked
```

```bash
build/boxarm ~/arm64-brew/bin/bash
```

872 libSystem/libiconv/libz/CoreFoundation exports are implemented: most go
through the generic signature-driven marshaller, the rest are hand-written
where Darwin's structs, flags or constants differ from glibc's. A native
Objective-C runtime provides 177 more (libobjc.A.dylib).

What works:

- **Loader (a small dyld):**
  - Loads a thin arm64 executable, or the arm64 slice of a universal binary, at its
    preferred address (guest address = host address).
  - Loads the arm64 dylibs it links: slid into free address space, with chained
    or classic rebases.
  - Binds two-level against those dylibs' export tries (re-exports, flat and weak lookups).
  - Runs initializers dependencies-first.
  - Install names are found through `@rpath`/`@loader_path`/`@executable_path`,
    the `@@HOMEBREW_PREFIX@@` placeholder in bottles (prefix guessed from a
    `.../Cellar/...` path, or `--homebrew-prefix`), `-L` dirs, and aliases for
    macOS system libraries shipped under other names
    (`/usr/lib/libncurses.5.4.dylib` → `libncursesw.6.dylib`).
  - libSystem, libiconv, libobjc and CoreFoundation bind to native thunks.
- **Thunks:**
  - Each import is an 8-byte arm64 stub (`svc; ret`).
  - Arguments are moved from Apple arm64 (x0–x7, v0–v7, packed stack args,
    variadic args in 8-byte stack slots, `va_list` = pointer) to x86_64 SysV.
  - printf/scanf/swprintf calls are marshalled by parsing the format string.
  - Integer-only signatures take a direct-call fast path.
  - errno stays in Darwin numbering on the guest side.
- **Darwin `FILE`:** the guest sees Darwin-layout `struct __sFILE` facades over host
  streams, so Darwin's inline `getc_unlocked`/`putc_unlocked`/`feof_unlocked`
  macros work.
- **Signals:**
  - Guest handlers run at the next block boundary, or as soon as the blocking call
    returns, on a nested CPU with the handler's mask applied.
  - Host masks are real (`sigprocmask`, `sigsuspend`, `sigpending`).
  - siglongjmp out of a handler unwinds correctly.
  - `SA_RESETHAND`, `SA_RESTART` and siginfo are supported, as are wait statuses with
    translated signal numbers.
- **Threads:**
  - Each `pthread_create` is a host thread running its own Dynarmic instance;
    guest memory is host memory, so threads share it directly.
  - Mutexes (normal, recursive, errorcheck, static initializers), condition
    variables (timed and relative waits), once, rwlocks, keys with destructors,
    attributes (detach state, stack size, caller-provided stacks), names,
    thread ids, `pthread_exit` (also from inside a callback, and from the main
    thread), `os_unfair_lock` and `__ulock_wait`/`__ulock_wake`.
  - Thread-local variables (`__thread`/`thread_local`) via `__tlv_bootstrap`,
    and `_tlv_atexit` destructors.
  - Atomics: ARMv8.1 LSE instructions (CAS, CASP, LDADD & co., SWP) and RCpc
    loads, which Apple's arm64 baseline uses inline but Dynarmic does not
    decode, are emulated with host atomics. Exclusive pairs (LDXR/STXR) use
    one exclusive monitor shared by every thread.
  - Homebrew's `pigz` compresses and decompresses on 1–32 threads.
- **Grand Central Dispatch and blocks:**
  - The blocks runtime: `_Block_copy`/`_Block_release`, `__block` variables,
    captured blocks.
  - libdispatch, natively: the main queue (served by `dispatch_main`), global
    queues, serial and concurrent queues with barriers, target queues,
    inactive/suspended queues and queue-specific data.
  - `dispatch_sync`/`async`/`after`/`apply`/`once` and their `_f` forms; groups
    (wait, notify); semaphores; `dispatch_time`/`dispatch_walltime`.
  - Sources: timer, data add/or/replace, read/write, process exit and signal.
  - Work runs on a pool of guest worker threads, which grows past the CPU
    count when its workers block.
- **Objective-C** (a native runtime reading the guest's own metadata):
  - Classes, metaclasses, categories (also on native classes), protocols,
    `+load` (classes before categories, dependencies first) and
    `+initialize` (superclasses first, once per class).
  - `objc_msgSend`/`objc_msgSendSuper2` with any signature (float and struct
    returns, `x8` indirect results, stack arguments), messages to nil,
    dynamic method resolution and `forwardingTargetForSelector:`.
  - A native `NSObject` that guest classes subclass, including across arm64
    dylibs (non-fragile ivars slide past a superclass's private ivars).
  - Reference counting with custom `retain`/`release` overrides honoured,
    autorelease pools (drained per GCD work item), `dealloc` and
    `.cxx_destruct`, zeroing weak references, and everything ARC emits:
    `objc_storeStrong`, the weak entry points, the return-value handoff
    (`objc_autoreleaseReturnValue` → `objc_retainAutoreleasedReturnValue`),
    property getters and setters (atomic, copy).
  - Blocks are objects (`__NSStackBlock__`, `__NSMallocBlock__`,
    `__NSGlobalBlock__`); `imp_implementationWithBlock`.
  - The runtime API: `objc_allocateClassPair`/`class_addIvar`/`class_addMethod`,
    swizzling, `class_copy*List`, ivars and properties, associated objects,
    `@synchronized`.
  - `@"..."` constant strings (ASCII and UTF-16) answer `UTF8String`,
    `length`, `characterAtIndex:`, `isEqual:`, `hash`; `-description` works.
- **zlib:** `/usr/lib/libz.1.dylib` binds to the host's zlib (custom
  allocators and `inflateBack` callbacks are routed back into guest code).
- **exec:** arm64 Mach-O programs (and `#!` scripts with an arm64 interpreter)
  are re-launched through boxarm with the same loader settings. Linux
  programs exec natively.
- **Darwin ABI translation:**
  - Values and flags: errno, open/fcntl/`*at` flags, clocks, sysconf/pathconf/confstr,
    nl_langinfo, locale_t masks.
  - Structs: `struct stat`, `struct dirent`, termios (flags, c_cc, speeds), regex
    (`regex_t`, 64-bit `regmatch_t`), passwd, sockaddr (`sa_len`) and addrinfo,
    timeval-taking calls.
  - fnmatch flags, rlimits, utsname and sysctl, pthread mutex/rwlock/once layouts,
    getopt globals.
  - `_FORTIFY_SOURCE` entry points, stack protector, setjmp/longjmp, terminal ioctls.
- **Callbacks into guest code** (qsort, tsearch, atexit, pthread_once,
  signal handlers, key destructors, blocks) run on a nested Dynarmic instance
  belonging to the calling thread.
- **Speed:**
  - Dynarmic fastmem over the identity map: direct host loads and stores.
  - A tight bash loop runs about 9× slower than native bash; startup is ~0.14 s.

Not yet: `pthread_cancel`, dispatch I/O and `dispatch_data`, vnode and Mach
port dispatch sources, `dispatch_block_create` and its wait/notify/cancel,
guest handlers for synchronous faults, `dlopen` of arm64 plugins, C++ runtime,
C++ and Objective-C exceptions (`@throw` reports the exception and aborts:
there is no guest unwinder), Foundation and other frameworks beyond the
CoreFoundation stubs libintl needs, tagged pointers, Swift, the commpage,
arm64e.

The native side is the host's glibc for now. Darling's x86_64 libSystem is
the intended target for full macOS semantics; the thunk layer does not
depend on which one it calls.

## Build

Needs CMake ≥ 3.16, Ninja or Make, a C++20 compiler and the Boost headers.
The tests also need clang and lld: test programs are built on Linux as arm64
Mach-O against a mini Darwin-ABI SDK (`tests/sdk/include`) and a
`libSystem.tbd` that `boxarm --print-libsystem-tbd` generates from the thunk
table.

```bash
git submodule update --init
```

```bash
cmake -S . -B build -G Ninja
```

```bash
ninja -C build
```

```bash
cd build && ctest --output-on-failure
```

With bottles fetched (see above), `-DBOXARM_BREW_PREFIX=<prefix>` adds tests
that run a bash script through the real Homebrew bash and compress through
a multithreaded Homebrew pigz.

## Run

```bash
build/boxarm build/tests/guest/wc tests/data/sample.txt
```

Use `-s` to trace thunk calls and syscalls, and `-v` (repeatable) for loader
and binding detail:

```bash
build/boxarm -v -s build/tests/guest/hello_libc
```

## Layout

```
src/macho/     Mach-O definitions, loader and import binding
src/cpu/       Dynarmic wrapper: one Cpu per guest thread (plus nested ones for callbacks)
src/darwin/    Process setup (stack, TSD, entry), svc dispatch, Darwin<->Linux ABI values
src/thunks/    Thunk runtime (stubs, marshalling, callbacks), the libSystem tables,
               signals, exec, threads, blocks, libdispatch, zlib, the Objective-C runtime
tests/guest/   arm64 test programs: freestanding (raw svc), libSystem-based, dylibs,
               Objective-C (MRR, ARC, across a dylib)
tests/sdk/     Mini Darwin-ABI headers used to build the libSystem-based tests
tests/brew/    Smoke tests for Homebrew's bash and pigz (optional)
tools/         fetch-bottles.py: arm64 Homebrew bottles into a prefix;
               gen-thunks.py: the generic thunk table from headers
externals/     Dynarmic (submodule)
```

## Thunk generator (Milestone 3)

The generic thunk table is generated from headers, not written by hand.
`src/thunks/libsystem.thunks` lists the functions the generic marshaller
can pass straight to glibc, and the headers they come from:

```
@include <string.h>
strlen                          # signature derived from the headers
__bzero = bzero                 # bound to another host function
vprintf = printf : i:pA         # explicit signature (va_list)
```

`tools/gen-thunks.py` reads the prototypes through clang's JSON AST twice:
glibc's headers decide whether a function can be called generically (no
callbacks, structs by value or long double), and the Darwin-ABI headers in
`tests/sdk/include` decide integer widths where they declare the function.
Any other disagreement stops the build of the table. Rerun it after editing
the manifest:

```bash
tools/gen-thunks.py src/thunks/libsystem.thunks tests/sdk/include src/thunks/libsystem_generated.c
```

The `thunk_table_up_to_date` test fails when the checked-in
`libsystem_generated.c` is stale. The cross-check found two functions the
hand-written table got wrong: Darwin's `wctype_t` is a 32-bit mask and
`wctrans_t` an int, so returning glibc's pointers truncated them. They are
now hand-written with small integer handles.

## Objective-C (Milestone 4)

Guest images keep their compiled Objective-C metadata in place; boxARM's
runtime (`src/thunks/objc.cpp`) reads it after loading and before any
initializer runs: selector references are uniqued, classes realized,
categories attached and protocols canonicalized, then each image's
`+load` methods run just before its initializers, as with libobjc's dyld
callbacks. Per-class state (method tables, caches) lives on the host,
reached through the class's `cache` word, which nothing but `objc_msgSend`
reads on Darwin.

Native classes (`NSObject`, the block classes, constant strings, `Protocol`)
are ordinary class objects whose methods are thunk stubs, so the two sides
mix freely: a guest class subclasses `NSObject` and overrides `-dealloc`, a
guest category adds methods to `NSObject`, and `+new` or `-copy` reach a
guest's `-init` or `-copyWithZone:` through `call_guest`.

`objc_msgSend` costs about 46 ns per send (a native one is ~2 ns): every
send leaves the JIT for a host hash lookup. Test programs link against
`libobjc.tbd`, which `boxarm --print-libobjc-tbd` writes.

## Next

- A guest-side `objc_msgSend` fast path (cache probe in arm64 code, host
  call only on a miss).
- A guest unwinder (compact unwind / DWARF), for C++ and Objective-C
  exceptions.
- Foundation: Darling's, or enough native classes for command-line tools.

## License

BoxArm is licensed under GNU GPL version 3. Its dependencies retain their
respective licenses. [GPLv3 text](LICENSE)
