project(OpenGL)

remove_sdk_framework(OpenGL)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

set(FRAMEWORK_VERSION "A")

include(darling_framework)

find_package(PkgConfig REQUIRED)
pkg_check_modules(PC_EGL egl)

include_directories(${PC_EGL_INCLUDE_DIRS})

generate_sdk_framework(OpenGL
    VERSION ${FRAMEWORK_VERSION}
    HEADER "include/OpenGL"
)

add_framework(OpenGL
    FAT
    CURRENT_VERSION
    VERSION ${FRAMEWORK_VERSION}

    SOURCES
        OpenGL.c

    DEPENDENCIES
        system
        GL
        GLU
        EGL
        CoreFoundation
        CoreGraphics
)

set_property(TARGET OpenGL APPEND_STRING PROPERTY LINK_FLAGS
    " -Wl,-reexport_library,${CMAKE_BINARY_DIR}/src/native/libGL.dylib \
    -Wl,-reexport_library,${CMAKE_BINARY_DIR}/src/native/libGLU.dylib ")
InstallSymlink(Versions/Current/Libraries
			"${CMAKE_INSTALL_PREFIX}/libexec/darling/System/Library/Frameworks/OpenGL.framework/Libraries")

if (BUILD_TARGET_ARM64)
    set(DYLIB_INSTALL_NAME "/System/Library/Frameworks/OpenGL.framework/Versions/${FRAMEWORK_VERSION}/OpenGL")
    add_darling_arm64_library(OpenGL_arm64_firstpass OpenGL.c arm64-egl.S arm64-gl.S)
    target_link_options(OpenGL_arm64_firstpass PRIVATE -Wl,-flat_namespace -Wl,-undefined,suppress)
endif ()
