# foobar2000 on Darling

The x86_64 build of foobar2000 2.26.3 exited at launch when AVFoundation did not re-export AVFAudio. Restoring the re-export exposed a second missing symbol, the CoreFoundation empty dictionary literal. With both symbols available, foobar2000 reached AppKit and exposed missing support for loading a controller's class-named nib, saving split-view layouts, registering table cell nibs, and converting view sizes to backing coordinates.

After rebuilding the affected framework targets and installing their x86_64 slices, foobar2000 stayed running in a fresh Darling prefix under Xvfb. The main window displayed the playlist sidebar and transport controls. A generated WAV passed as a guest-local path did not appear in the playlist, and the isolated audio sink captured silence for the 12.26-second recording. The log still showed an array-bounds exception. File loading, playback, and transport behavior remain open.

Runtime verification used the merged development build. Both submodule patches were also checked against clean copies of the pinned submodule revisions.
