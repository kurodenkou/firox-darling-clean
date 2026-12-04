set(SUBFRAMEWORK_VERSION "A")

generate_sdk_subframework(LaunchServices
	BASE_PATH ${coreservices_sdk_path}
	VERSION ${SUBFRAMEWORK_VERSION}
	HEADER "../../include/LaunchServices"
)

set(LaunchServices_sources
	LaunchServices.c
	LaunchServices.cpp
	LSApplicationProxy.m
	LSApplicationWorkspace.m
	LSRunning.m
	constants.c
	LSInfo.m
	LSOpen.m
	UTType.m
)

add_framework(LaunchServices
	FAT
	CURRENT_VERSION
	VERSION ${SUBFRAMEWORK_VERSION}
	PARENT "CoreServices"

	SOURCES ${LaunchServices_sources}

	DEPENDENCIES
		CoreFoundation
		Foundation
		cxx
		icucore
		system
		CarbonCore
		FMDB
)

add_subdirectory(launchservicesd)

if (BUILD_TARGET_ARM64)
    set(DYLIB_INSTALL_NAME "/System/Library/Frameworks/CoreServices.framework/Versions/A/Frameworks/LaunchServices.framework/Versions/${SUBFRAMEWORK_VERSION}/LaunchServices")
    add_darling_arm64_library(LaunchServices_arm64 ${LaunchServices_sources})
    target_compile_definitions(LaunchServices_arm64 PRIVATE U_SHOW_CPLUSPLUS_API=1)
    target_link_libraries(LaunchServices_arm64 PRIVATE
        system_arm64 CoreFoundation_arm64_firstpass FMDB_arm64 CarbonCore_arm64
        icucore_arm64_firstpass cxx_arm64_firstpass sqlite_arm64)
    target_link_options(LaunchServices_arm64 PRIVATE -Wl,-flat_namespace -Wl,-undefined,suppress)
endif ()
