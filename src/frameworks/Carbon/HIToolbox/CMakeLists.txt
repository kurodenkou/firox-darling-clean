project(HIToolbox)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "994.6.0")

set(SUBFRAMEWORK_VERSION "A")

generate_sdk_subframework(HIToolbox
	BASE_PATH ${carbon_sdk_path}
	VERSION ${SUBFRAMEWORK_VERSION}
	HEADER "include/HIToolbox"
)

set(HIToolbox_sources
	src/Keyboards.cpp
	src/Events.cpp
	src/CarbonEventsCore.c
	src/MacApplication.c
	src/MacWindows.cpp
	src/TextInputSources.mm
	src/IBCarbonRuntime.c
	src/constants.c
)

add_framework(HIToolbox
	FAT
	CURRENT_VERSION
	VERSION ${SUBFRAMEWORK_VERSION}
	PARENT "Carbon"

	SOURCES ${HIToolbox_sources}

	DEPENDENCIES
		CoreFoundation
		CoreGraphics
		Foundation
		system
)

if (BUILD_TARGET_ARM64)
    set(DYLIB_INSTALL_NAME "/System/Library/Frameworks/Carbon.framework/Versions/A/Frameworks/HIToolbox.framework/Versions/${SUBFRAMEWORK_VERSION}/HIToolbox")
    add_darling_arm64_library(HIToolbox_arm64 ${HIToolbox_sources})
    target_link_libraries(HIToolbox_arm64 PRIVATE system_arm64 CoreFoundation_arm64_firstpass CoreGraphics_arm64_firstpass)
    # CoreGraphics's first-pass dylib records IOKit's guest install name.
    target_link_options(HIToolbox_arm64 PRIVATE
        -Wl,-flat_namespace -Wl,-undefined,suppress
        "-Wl,-dylib_file,/System/Library/Frameworks/IOKit.framework/Versions/A/IOKit:$<TARGET_FILE:IOKit_arm64_firstpass>")
    add_dependencies(HIToolbox_arm64 IOKit_arm64_firstpass)
endif ()
