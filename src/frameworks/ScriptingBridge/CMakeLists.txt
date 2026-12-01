project(ScriptingBridge)

remove_sdk_framework(ScriptingBridge)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

set(FRAMEWORK_VERSION "A")

generate_sdk_framework(ScriptingBridge
    VERSION ${FRAMEWORK_VERSION}
    HEADER "include/ScriptingBridge"
)

set(ScriptingBridge_sources
		src/SBApplication.m
		src/SBElementArray.m
		src/SBObject.m
)

add_framework(ScriptingBridge
	FAT
	CURRENT_VERSION
	VERSION ${FRAMEWORK_VERSION}

    SOURCES ${ScriptingBridge_sources}

	DEPENDENCIES
		system
        objc
		Foundation
)

if (BUILD_TARGET_ARM64)
    set(DYLIB_INSTALL_NAME "/System/Library/Frameworks/ScriptingBridge.framework/Versions/${FRAMEWORK_VERSION}/ScriptingBridge")
    add_darling_arm64_library(ScriptingBridge_arm64_firstpass ${ScriptingBridge_sources})
    target_link_options(ScriptingBridge_arm64_firstpass PRIVATE -Wl,-flat_namespace -Wl,-undefined,suppress)
endif ()
