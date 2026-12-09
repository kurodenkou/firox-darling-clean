project(MediaPlayer)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

set(FRAMEWORK_VERSION "A")

generate_sdk_framework(MediaPlayer
    VERSION ${FRAMEWORK_VERSION}
    HEADER "include/MediaPlayer"
)

include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Only what apps link against so far (Orion 1.1.4: MPNowPlayingInfoCenter),
# enough for them to load.
add_framework(MediaPlayer
    FAT
    CURRENT_VERSION
    VERSION ${FRAMEWORK_VERSION}

    SOURCES
        src/MPNowPlayingInfoCenter.m

    DEPENDENCIES
        system
        objc
        Foundation
)

if (BUILD_TARGET_ARM64)
    set(DYLIB_INSTALL_NAME "/System/Library/Frameworks/MediaPlayer.framework/Versions/${FRAMEWORK_VERSION}/MediaPlayer")
    add_darling_arm64_library(MediaPlayer_arm64_firstpass src/MPNowPlayingInfoCenter.m)
    target_link_libraries(MediaPlayer_arm64_firstpass PRIVATE
        system_arm64
        objc_arm64_firstpass
        CoreFoundation_arm64_firstpass
        Foundation_arm64_firstpass
        CFNetwork_arm64_firstpass)
    target_link_options(MediaPlayer_arm64_firstpass PRIVATE
        -Wl,-no_implicit_dylibs)
endif ()
