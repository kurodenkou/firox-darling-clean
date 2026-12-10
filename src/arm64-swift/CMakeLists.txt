set(DARLING_SWIFT_ARM64_RUNTIME "" CACHE PATH
	"Directory containing the arm64 Swift runtime, overlays, and Combine binary")
if (NOT DARLING_SWIFT_ARM64_RUNTIME)
	return()
endif ()

set(swift_runtime_names Core Darwin ObjectiveC Dispatch CoreFoundation CoreGraphics Foundation os XPC
	_Concurrency _StringProcessing _RegexParser)
set(swift_runtime_destinations)
foreach(name IN LISTS swift_runtime_names)
	list(APPEND swift_runtime_destinations "usr/lib/swift/libswift${name}.dylib")
endforeach ()

set(combine_framework "${CMAKE_INSTALL_PREFIX}/libexec/darling/System/Library/Frameworks/Combine.framework")
InstallSymlink(A "${combine_framework}/Versions/Current")
InstallSymlink(Versions/Current/Combine "${combine_framework}/Combine")
list(APPEND swift_runtime_destinations "System/Library/Frameworks/Combine.framework/Versions/A/Combine")

cmake_policy(SET CMP0087 NEW)
foreach(destination IN LISTS swift_runtime_destinations)
	get_filename_component(file "${destination}" NAME)
	set(source "${DARLING_SWIFT_ARM64_RUNTIME}/${file}")
	if (NOT EXISTS "${source}")
		message(FATAL_ERROR "DARLING_SWIFT_ARM64_RUNTIME is missing ${file}")
	endif ()
	install(CODE "
		execute_process(COMMAND \"${CMAKE_COMMAND}\"
			\"-DLIPO=$<TARGET_FILE:lipo>\"
			\"-DSOURCE=${source}\"
			\"-DDESTINATION=\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/libexec/darling/${destination}\"
			-P \"${DARLING_TOP_DIRECTORY}/cmake/install_swift_arm64.cmake\"
			RESULT_VARIABLE failed)
		if (failed)
			message(FATAL_ERROR \"Could not install arm64 Swift runtime image ${file}\")
		endif ()
	")
endforeach ()
