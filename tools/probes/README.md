# Test probes

Small programs and scripts used while getting Sublime Text, the Apple menu
and iTerm2 to work under Darling: Objective-C and C probes (build them into
.dylibs to load into an app) and Python scripts that drive an app and check
what it does.

They used to live in `build/`, next to their logs and compiled .dylibs; only
the sources are kept here. The iTerm2 versions they were run against are
fetched with `tools/get-iterm-compat.sh`.
