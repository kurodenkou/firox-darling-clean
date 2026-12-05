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
