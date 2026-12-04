# Cross-architecture framework bridge (experimental)
Persistent private socketpair RPC between an ARM64 Mach-O client and an
x86_64 Mach-O helper. Native CFString objects have session-local opaque
handles, retain/release and stale-handle rejection. The helper also invokes
audited NSString selectors length, intValue and boolValue using native
Objective-C. No raw object pointers cross the wire.

Build with Darwin-targeting clang and a Darling SDK (with Mach-O linker):
```sh
cd tools/framework-bridge
clang -target x86_64-apple-macos10.15 -isysroot "$SDK" native.c objc-dispatch.m -framework CoreFoundation -framework Foundation -o native
clang -target arm64-apple-macos11 -isysroot "$SDK" guest.c client.c -o guest
file native guest
python3 smoke.py ./native ./guest
```
The launcher must preserve stdin/stdout and accept host executable paths.
The client API is single-caller, and a transport failure poisons the
connection. Protocol v3 is incompatible with earlier prototypes.
Smoke tests cover UTF-16 lengths, ownership, stale handles, malformed UTF-8,
native NSString length and signed intValue, and rejected selectors.
The bridge assumes Darling's CFString/NSString toll-free bridging works.
No full Darling build or runtime test has been performed.

Next: guest proxy classes, generated Mach-O framework shims, dedicated
transport descriptors, main-thread AppKit dispatch and callback protocol.
This is not transparent dyld bridging and does not yet support VLC.
