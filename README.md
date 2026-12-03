# boxARM

Run arm64-only macOS binaries on x86_64 Linux, as the CPU layer of Firox.
Darling is the OS layer (the "Wine"); boxARM translates arm64 to x86_64 with
[Dynarmic](https://github.com/yuzu-mirror/dynarmic) (the "Box64/Rosetta").
See [docs/DESIGN.md](docs/DESIGN.md) for the design and milestones.

## Status: Milestone 2 (CLI tools using libSystem)

arm64 command-line programs that use libSystem run: their imports are bound
to thunks that call native x86_64 glibc, translating the Darwin ABI on the
way. 454 libSystem exports are implemented (339 through the generic
signature-driven marshaller, 102 hand-written, 13 data symbols).

What works:

- **Loader:** thin arm64 or the arm64 slice of a universal binary, mapped at
  its preferred addresses (guest address = host address). Rebases and binds
  in both `LC_DYLD_CHAINED_FIXUPS` and classic `LC_DYLD_INFO_ONLY` form
  (including lazy binds, resolved eagerly). Unknown imports bind to a stub
  that names the function if it is ever called.
- **Thunks:** each import is an 8-byte arm64 stub (`svc; ret`). Arguments are
  moved from Apple arm64 (x0–x7, v0–v7, packed stack args, variadic args in
  8-byte stack slots, `va_list` = pointer) to x86_64 SysV. printf- and
  scanf-family calls are marshalled by parsing the format string (positional
  args, `*` widths, Apple's 64-bit `long double`). errno is kept in Darwin
  numbering on the guest side.
- **Callbacks into guest code** (qsort/bsearch comparators, atexit,
  pthread_once) run on a nested Dynarmic instance.
- **Darwin ABI translation:** errno values, open/fcntl/`*at` flags,
  `struct stat`, `struct dirent`, clock ids, sysconf names, signal numbers,
  locale categories, rlimits, utsname, sysctlbyname (hw.ncpu, hw.memsize…),
  pthread mutex/once layouts and static initializers, Darwin getopt globals
  (no argv permutation, `optreset`), inline ctype via `_DefaultRuneLocale`,
  `_FORTIFY_SOURCE` `__*_chk` entry points, stack protector, setjmp/longjmp
  on guest registers, `__assert_rtn`, `_NSGetArgv` & co.
- **Raw traps:** `svc #0x80` BSD syscalls and Mach traps still work for code
  that issues them directly.

Not yet: threads (`pthread_create` fails with EAGAIN), delivery of guest
signal handlers, thread-local variables (`__tlv_bootstrap`), C++ runtime,
Objective-C, frameworks beyond libSystem, the commpage, arm64e.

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
src/thunks/    Thunk runtime (stubs, marshalling, callbacks) and the libSystem tables
tests/guest/   arm64 test programs: freestanding (raw svc) and libSystem-based
tests/sdk/     Mini Darwin-ABI headers used to build the libSystem-based tests
externals/     Dynarmic (submodule)
```

## Next: Milestone 3

Generate the thunk tables from headers instead of writing them by hand. The
generic table in `src/thunks/libsystem_generic.c` (name, signature, native
function) is already in the shape a generator would emit.
