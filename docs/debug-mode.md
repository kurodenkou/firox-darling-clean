# Darling runtime debugging

Use `darling --debug shell ...` or `darling --debug=all exec /host/path/to/binary`. Options must precede the command. Categories can be comma-separated: loader, dyld, objc, stubs, graphics, crash, all. The default enables loader, objc, stubs and crash. Unknown categories fail with status 2.

`--debug-log=/absolute/path` appends stderr to a private regular file owned by the invoking user (mode 0600 for new files; existing files must not grant group/other access). Symlinks are rejected. Without this option, use `2>&1 | tee logfile` to capture both streams. The launcher records its build branch and commit, PID, selected category mask and command exit status. Guest environment flags are passed through shellspawn, not enabled globally.

Example:

```sh
podman exec --user 1000:1000 --env DISPLAY --env DPREFIX=/home/hedgy13/.darling darling /usr/bin/darling --debug=objc,stubs,crash shell /usr/bin/env LIBGL_ALWAYS_SOFTWARE=1 '/Volumes/SystemRoot/home/hedgy13/Applications/Sublime Text.app/Contents/MacOS/sublime_text' 2>&1 | tee sublime-debug.log
```

Current implementation enables existing dyld, Objective-C, stub and Mesa/EGL diagnostic flags. The crash category currently reports command exit status, not a stack trace. Exception reasons, structured crash reports, JIT, syscall, IPC and filesystem instrumentation are future work. Diagnostic output may contain private paths or application data; review before sharing. No runtime verification has yet been performed.
