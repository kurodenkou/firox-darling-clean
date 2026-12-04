# Puts this fork's ARM64 builds into the installed files.
#
# Every ARM64 library (add_darling_arm64_library, or a target given to
# darling_arm64_install_slice) is a separate, ARM64-only file in the
# build folder. `make install` installs the Intel files only, so this
# merges each ARM64 build into the installed file with the same install
# name, as an extra architecture, like a macOS universal binary. dyld
# (the ARM64 /usr/lib/dyld) and the system libraries it loads then have
# the arm64 slices ARM64 apps need.
#
# Added last in the top-level CMakeLists.txt, so its install rules run
# after everything else is installed.

if (NOT BUILD_TARGET_ARM64)
	return()
endif ()
if (CMAKE_VERSION VERSION_LESS 3.14)
	message(FATAL_ERROR "TARGET_arm64 needs CMake 3.14 or newer to install its arm64 slices")
endif ()
# expand $<TARGET_FILE:...> in install(CODE) (the top level asks for 3.13)
cmake_policy(SET CMP0087 NEW)

get_property(slices GLOBAL PROPERTY DARLING_ARM64_SLICES)

# One build per install name: where a library has a first pass and a
# final ARM64 build, install the final one (as the Intel side does).
set(names "")
foreach(entry IN LISTS slices)
	string(FIND "${entry}" "|" bar)
	string(SUBSTRING "${entry}" 0 ${bar} name)
	math(EXPR bar "${bar} + 1")
	string(SUBSTRING "${entry}" ${bar} -1 target)
	string(MAKE_C_IDENTIFIER "${name}" key)

	if (NOT DEFINED slice_${key})
		list(APPEND names "${name}")
		set(slice_${key} "${target}")
	elseif (slice_${key} MATCHES "_firstpass$" AND NOT target MATCHES "_firstpass$")
		set(slice_${key} "${target}")
	endif ()
endforeach ()

list(LENGTH names count)
message(STATUS "arm64: ${count} arm64 slices will be added to the installed files")

# RPM packaging installs individual components into separate staging roots.
# Run the merge in each component's install pass, after its Intel files.
# ALL_COMPONENTS requires CMake 3.21; retain the legacy full-install path.
if (CMAKE_VERSION VERSION_GREATER_EQUAL 3.21)
	set(merge_component ALL_COMPONENTS)
else ()
	set(merge_component "")
endif ()

foreach(name IN LISTS names)
	string(MAKE_C_IDENTIFIER "${name}" key)
	install(CODE "execute_process(COMMAND \"${CMAKE_COMMAND}\"
		\"-DLIPO=$<TARGET_FILE:lipo>\"
		\"-DINSTALLED=\$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/libexec/darling${name}\"
		\"-DSLICE=$<TARGET_FILE:${slice_${key}}>\"
		-P \"${DARLING_TOP_DIRECTORY}/cmake/merge_arm64_slice.cmake\"
		RESULT_VARIABLE failed)
	if (failed)
		message(FATAL_ERROR \"arm64: couldn't add the arm64 slice of ${name}\")
	endif ()" ${merge_component})
endforeach ()
