# Firox's changes to Darling's submodules

Every folder in `src/external` is one of upstream Darling's submodules, at the
version upstream recorded. Firox's changes to them are kept here, one patch
per submodule: `patches/<folder>.patch` changes `src/external/<folder>`.
Most of them add the ARM64 build target (`BUILD_TARGET_ARM64`); the larger
ones are `cocotron`, `xnu` and `foundation`.

The exception is `src/external/tcl`, which Firox adds: it is upstream Tcl
(tcltk/tcl, tag `core-8-5-19`), unmodified. Its build files are in
`src/frameworks/Tcl`, so it needs no patch.

## Getting the source

```sh
git clone https://github.com/<owner>/<repo>.git darling
cd darling
git submodule update --init --recursive
tools/firox-patches apply
```

Then build as usual.

## Changing a patched submodule

```sh
tools/firox-patches apply               # if not applied yet
# edit files in src/external/cocotron ...
tools/firox-patches refresh cocotron    # writes patches/cocotron.patch
git add patches/cocotron.patch && git commit
```

A submodule without a patch yet: edit it, then
`tools/firox-patches new src/external/<folder>`.

`tools/firox-patches status` shows which patches are applied, and
`tools/firox-patches unapply` takes them back out (for example before
`git submodule update`, or to see upstream's version).

Each patch starts with three lines saying which submodule it's for and the
upstream commit it was made against. `git apply` skips them.

## Deliberate differences from upstream

These are intended, for running ARM64 programs through the JIT on x86-64
hosts:

- Most of xnu's `machine/` headers (`patches/xnu.patch`) always include the
  Intel (i386) version. Only `_mcontext.h`, `_structs.h`, `syscall_sw.h`,
  `thread_status.h` and `cpu_capabilities.h` still choose between ARM and
  Intel.
- The SDK (`Developer/.../MacOSX.sdk/SDKSettings.plist`) is macOS 11.0
  rather than 10.13, for every build.
