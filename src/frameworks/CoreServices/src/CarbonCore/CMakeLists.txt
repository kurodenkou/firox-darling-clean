set(CarbonCore_SRCS
	CoreEndian.cpp
	Multiprocessing.cpp
	TextUtils.cpp
	MacMemory.cpp
	MacLocales.cpp
	UnicodeUtilities.cpp
	UnicodeConverter.cpp
	Gestalt.cpp
	FileManager.cpp
	DateTimeUtils.cpp
	FixMath.cpp
	ToolUtils.cpp
	Math64.cpp
	DriverSynchronization.cpp
	DriverServices.cpp
	Components.cpp
	OpenTransport.cpp
	Timer.cpp
	TextCommon.cpp
	TextEncodingConverter.cpp
	ComponentManager.cpp
	Files.cpp
	Resources.cpp
	ResourcesImpl.cpp
	MacErrors.cpp
	UserBreak.cpp
	Debugging.cpp
	CoreServicesPriv.cpp
	BackupCore.c
)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "945.0.0")

set(SUBFRAMEWORK_VERSION "A")

generate_sdk_subframework(CarbonCore
	BASE_PATH ${coreservices_sdk_path}
	VERSION ${SUBFRAMEWORK_VERSION}
	HEADER "../../include/CarbonCore"
)

add_framework(CarbonCore
	FAT
	CURRENT_VERSION
	VERSION ${SUBFRAMEWORK_VERSION}
	PARENT "CoreServices"

	SOURCES 
		${CarbonCore_SRCS}
	
	DEPENDENCIES
		CoreFoundation
		Foundation
		system
		cxx
		icucore
		iconv
)

if (BUILD_TARGET_ARM64)
    set(DYLIB_INSTALL_NAME "/System/Library/Frameworks/CoreServices.framework/Versions/A/Frameworks/CarbonCore.framework/Versions/${SUBFRAMEWORK_VERSION}/CarbonCore")
    add_darling_arm64_library(CarbonCore_arm64 ${CarbonCore_SRCS})
    target_compile_definitions(CarbonCore_arm64 PRIVATE U_SHOW_CPLUSPLUS_API=1)
    target_link_libraries(CarbonCore_arm64 PRIVATE system_arm64
        CoreFoundation_arm64_firstpass icucore_arm64_firstpass cxx_arm64_firstpass)
    target_link_options(CarbonCore_arm64 PRIVATE -Wl,-flat_namespace -Wl,-undefined,suppress)
endif ()
