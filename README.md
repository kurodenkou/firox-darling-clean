# boxARM

Run arm64-only macOS binaries on x86_64 Linux, as the CPU layer of Firox.
Darling is the OS layer (the "Wine"); boxARM translates arm64 to x86_64 with
[Dynarmic](https://github.com/yuzu-mirror/dynarmic) (the "Box64/Rosetta").
See [docs/DESIGN.md](docs/DESIGN.md) for the design and milestones.

## Status: Milestone 1 (static hello world)

Working:

- Mach-O loader: thin arm64 or the arm64 slice of a universal binary,
  segments mapped at their preferred addresses (guest address = host address)
- Rebases in both `LC_DYLD_CHAINED_FIXUPS` and classic `LC_DYLD_INFO_ONLY` form
- `LC_MAIN` entry (`main(argc, argv, envp, apple)`, returning from it exits)
  and `LC_UNIXTHREAD` entry (the latter untested: lld cannot produce it)
- Dynarmic A64 JIT running guest code; `TPIDRRO_EL0` TSD, 24 MHz counter
- `svc #0x80` trap dispatch: BSD syscalls (carry-flag errors, Darwin errno),
  Mach traps (negative x16), indirect `syscall()`
- `LinuxBackend`: exit, read/write/open/openat/close, lseek, mmap/munmap/
  mprotect, getpid & friends, access, unlink, kill, fcntl, a few ioctls,
  gettimeofday, getentropy; Mach self-port traps, vm_allocate/deallocate,
  mach_timebase_info

Refused with a clear message, not crashed: binaries that import symbols
(that's Milestone 2), arm64e slices, non-arm64 files.

## Build

Needs CMake ≥ 3.16, Ninja or Make, a C++20 compiler and the Boost headers.
The tests also need clang and lld (to build arm64 Mach-O test programs on
Linux).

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
build/boxarm build/tests/guest/hello
```

Use `-s` to trace guest syscalls and `-v` (repeatable) for loader detail:

```bash
build/boxarm -v -s build/tests/guest/cmain foo bar
```

## Layout

```
src/macho/     Mach-O definitions and the executable loader
src/cpu/       Dynarmic wrapper: one Cpu per guest thread
src/darwin/    Guest process setup (stack, TSD, entry) and trap dispatch
tests/guest/   Freestanding arm64 test programs (raw svc #0x80, no imports)
externals/     Dynarmic (submodule)
```

## Next: Milestone 2

dyld-style binding of imports to thunks into Darling's native x86_64
libSystem, starting with ~200 libc and Mach functions, plus the commpage
and Darwin `stat`/`termios` struct translation.
