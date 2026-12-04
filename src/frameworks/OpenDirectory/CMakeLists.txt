project(OpenDirectory)

remove_sdk_framework(OpenDirectory)

add_subdirectory(CFOpenDirectory)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

set(FRAMEWORK_OPENDIRECTORY_VERSION "A")

generate_sdk_framework(OpenDirectory
    VERSION ${FRAMEWORK_OPENDIRECTORY_VERSION}
    HEADER "include/OpenDirectory"
)

set(OpenDirectory_sources
    src/OpenDirectory.m
    src/NSODSession.m
    src/ODSession.m
    src/NSODNode.m
    src/ODNode.m
    src/NSODRecord.m
    src/ODRecord.m
    src/NSODQuery.m
    src/ODQuery.m
    src/NSODContext.m
    src/ODContext.m
    src/ODConfiguration.m
    src/ODModuleEntry.m
    src/ODMappings.m
    src/ODAttributeMap.m
    src/ODRecordMap.m
)

add_framework(OpenDirectory
    FAT
    CURRENT_VERSION
    VERSION ${FRAMEWORK_OPENDIRECTORY_VERSION}

    SOURCES ${OpenDirectory_sources}

    DEPENDENCIES
        system
        objc
        Foundation
)

reexport(OpenDirectory CFOpenDirectory ${CMAKE_BINARY_DIR}/src/frameworks/OpenDirectory/CFOpenDirectory/CFOpenDirectory)

if (BUILD_TARGET_ARM64)
    set(DYLIB_INSTALL_NAME "/System/Library/Frameworks/OpenDirectory.framework/Versions/${FRAMEWORK_OPENDIRECTORY_VERSION}/OpenDirectory")
    add_darling_arm64_library(OpenDirectory_arm64 ${OpenDirectory_sources})
    target_link_libraries(OpenDirectory_arm64 PRIVATE
        system_arm64 objc_arm64_firstpass CoreFoundation_arm64_firstpass CFOpenDirectory_arm64)
    target_link_options(OpenDirectory_arm64 PRIVATE -Wl,-flat_namespace -Wl,-undefined,suppress)
    target_link_options(OpenDirectory_arm64 PRIVATE
        "-Wl,-reexport_library,$<TARGET_FILE:CFOpenDirectory_arm64>")
endif ()
