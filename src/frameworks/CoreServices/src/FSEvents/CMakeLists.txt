set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1239.200.12")

set(SUBFRAMEWORK_VERSION "A")

generate_sdk_subframework(FSEvents
	BASE_PATH ${coreservices_sdk_path}
	VERSION ${SUBFRAMEWORK_VERSION}
	HEADER "../../include/FSEvents"
)

add_framework(FSEvents
	FAT
	CURRENT_VERSION
	VERSION ${SUBFRAMEWORK_VERSION}
	PARENT "CoreServices"
	SOURCES
		FSEvents.m
		FSEventsImpl.m
	DEPENDENCIES
		CoreFoundation
		Foundation
		system
)

add_darling_executable(fseventsd fseventsd.m)
target_link_libraries(fseventsd system Foundation CarbonCore)

install(TARGETS fseventsd DESTINATION libexec/darling/usr/sbin)
install(CODE "execute_process(COMMAND ${SETCAP_EXECUTABLE} \"cap_sys_admin+ep\" \"${CMAKE_INSTALL_PREFIX}/libexec/darling/usr/sbin/fseventsd\")")

if (BUILD_TARGET_ARM64)
    set(DYLIB_INSTALL_NAME "/System/Library/Frameworks/CoreServices.framework/Versions/A/Frameworks/FSEvents.framework/Versions/${SUBFRAMEWORK_VERSION}/FSEvents")
    add_darling_arm64_library(FSEvents_arm64 FSEvents.m FSEventsImpl.m)
    target_link_libraries(FSEvents_arm64 PRIVATE system_arm64 CoreFoundation_arm64_firstpass)
    target_link_options(FSEvents_arm64 PRIVATE -Wl,-flat_namespace -Wl,-undefined,suppress)
endif ()
