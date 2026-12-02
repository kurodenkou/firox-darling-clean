# Run by `make install` (see src/arm64-slices): adds an ARM64 build to the
# installed file with the same install name, as one more architecture.
#
#   cmake -DLIPO=<lipo> -DINSTALLED=<installed file> -DSLICE=<arm64 build> -P merge_arm64_slice.cmake
#
# Installing again replaces the arm64 slice instead of adding a second one.

foreach(var LIPO INSTALLED SLICE)
	if (NOT ${var})
		message(FATAL_ERROR "merge_arm64_slice: ${var} not set")
	endif ()
endforeach ()

if (NOT EXISTS "${INSTALLED}")
	message(STATUS "arm64: ${INSTALLED} isn't installed, skipping its arm64 slice")
	return()
endif ()
if (NOT EXISTS "${SLICE}")
	message(FATAL_ERROR "arm64: ${SLICE} hasn't been built (run make first)")
endif ()

# frameworks install their binaries behind symlinks: change the real file
get_filename_component(target "${INSTALLED}" REALPATH)

execute_process(COMMAND "${LIPO}" "${target}" -verify_arch arm64
	RESULT_VARIABLE has_arm64 OUTPUT_QUIET ERROR_QUIET)
if (has_arm64 EQUAL 0)
	set(args "${target}" -replace arm64 "${SLICE}" -output "${target}")
else ()
	set(args -create "${target}" "${SLICE}" -output "${target}")
endif ()

execute_process(COMMAND "${LIPO}" ${args} RESULT_VARIABLE failed)
if (failed)
	message(FATAL_ERROR "arm64: lipo couldn't add ${SLICE} to ${target}")
endif ()
message(STATUS "arm64: ${target}")
