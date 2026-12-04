# Cross-architecture framework bridge (experimental)
This first proof of concept keeps the ARM64 and x86_64 Objective-C/CF runtimes
in separate Darling processes. An ARM64 Mach-O client sends bounded UTF-8
bytes to an x86_64 Mach-O helper, which executes real CoreFoundation calls
and returns a scalar UTF-16 length. No native object pointers cross the
boundary. This is not a dyld shim or a VLC fix yet.

Build with a Darwin-targeting clang and a Darling SDK containing the
corresponding libSystem and CoreFoundation link libraries (set SDK to that
SDK and use the appropriate Darling cross compiler):
```sh
cd tools/framework-bridge
clang -target x86_64-apple-macos10.15 -isysroot "$SDK" native.c -framework CoreFoundation -o native
clang -target arm64-apple-macos11 -isysroot "$SDK" guest.c -o guest
file native guest
python3 smoke.py ./native ./guest
```
The compiler must have a Mach-O linker configured. Run the smoke test in
an installed Darling environment with ARM64 support. It assumes the
Darling launcher preserves stdin/stdout and accepts host executable paths.
The helper serves one request and exits. The private socketpair prevents
unrelated processes from connecting; there is no arbitrary symbol dispatch.
The smoke test covers empty, ASCII, accented and supplementary characters.
No full Darling build or runtime test has been performed for this prototype.

Next: persistent transport and explicit opaque object handles, retain/release,
main-thread dispatch, callback protocol, and generated ARM64 Mach-O shims.
Do not bypass dyld's architecture validation or share raw Objective-C objects.
Cocoa/AppKit and VLC are not supported by this prototype.
