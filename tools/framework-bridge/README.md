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
connection. Protocol v4 is incompatible with earlier prototypes.
Smoke tests cover UTF-16 lengths, ownership, stale handles, malformed UTF-8,
native NSString length and signed intValue, and rejected selectors.
The bridge assumes Darling's CFString/NSString toll-free bridging works.
No full Darling build or runtime test has been performed.

Synchronous callbacks: FB_INVOKE_CALLBACK sends a native scalar event to the guest; the guest may make nested framework calls and returns a scalar or error. Recursion is bounded to 16 levels. One owning thread per connection; no unsolicited or asynchronous events. The smoke client exercises a nested length call. This is a synthetic callback trigger, not an AppKit delegate.

An explicit FBStringProxy Objective-C class is provided. Build the ARM64 client/proxy dylib with:
```sh
clang -target arm64-apple-macos11 -isysroot "$SDK" -dynamiclib client.c proxy.m -framework Foundation -Wl,-install_name,@rpath/libFiroxFrameworkBridge.dylib -o libFiroxFrameworkBridge.dylib
```
The proxy requires manual reference counting and a client that outlives it. It is not a transparent system framework replacement.

Next: generated system framework shims, dedicated transport descriptors, main-thread AppKit dispatch and asynchronous callbacks.
This is not transparent dyld bridging and does not yet support VLC.

## Fedora RPM packaging
The branch also enables slice merging during component-scoped CMake installs
(CMake 3.21+) and checks Cocoa and AppKit for both architectures during RPM
packaging. This uses the existing ARM64 Cocotron implementation, not the RPC
proxy. Run the portable transport regression with `bash tools/framework-bridge/check.sh`.
Rebuild RPMs with the repository's Fedora 45 script, install the matching
packages, and rerun the original VLC command. A passing slice check does not
prove VLC compatibility. The RPC prototype remains opt-in and is not installed
as a replacement for Cocoa.
