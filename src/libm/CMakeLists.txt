project(darling-libsystem_m)

cmake_minimum_required(VERSION 3.13)
enable_language(C ASM)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -D__DARWIN_UNIX03 -fPIC -w -ggdb -O0 -DBUILDING_FOR_CARBONCORE_LEGACY -funroll-loops") # -DBUILDING_FOR_CARBONCORE_LEGACY")
set(CMAKE_ASM_FLAGS "${CMAKE_ASM_FLAGS} -DBUILDING_FOR_CARBONCORE_LEGACY")
set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -nostdlib")

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/Source)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../libc/darwin)
add_definitions(-DPRIVATE)

if (TARGET_i386 OR TARGET_x86_64)
	set(libm_intel_flags -msse -msse2 -msse3)
	include_directories(${CMAKE_CURRENT_SOURCE_DIR}/Source/Intel)
	add_definitions(-Dmovsxw=movsw)
endif ()

set(libm_sources
	Source/abs.c
	Source/sincos.c
	Source/exp10.c
	#Source/nan.c
	#Source/nanl.c
	#Source/version_info.c
)
set_source_files_properties(Source/sincos.c PROPERTIES COMPILE_FLAGS "-fno-builtin")
# pow(10, x) is otherwise folded into __exp10, the very function being defined
set_source_files_properties(Source/exp10.c PROPERTIES COMPILE_FLAGS "-fno-builtin")

if (TARGET_i386 OR TARGET_x86_64)
	set(libm_sources ${libm_sources}
		Source/Intel/acos.c
		Source/Intel/asin.c
		Source/Intel/atan.c
		Source/Intel/complex.c
		Source/Intel/containsNothingIntel.c
		Source/Intel/e_acosh.c
		Source/Intel/e_atanh.c
		Source/Intel/e_cosh.c
		Source/Intel/e_j0.c
		Source/Intel/e_j1.c
		Source/Intel/e_jn.c
		Source/Intel/e_sinh.c
		Source/Intel/expf_logf_powf.c
		Source/Intel/fenv.c
		Source/Intel/fmaf.c
		Source/Intel/nan.c
		Source/Intel/nanl.c
		Source/Intel/rndtol.c
		Source/Intel/s_asinh.c
		Source/Intel/sincostan.c
		Source/Intel/s_matherr.c
		Source/Intel/s_tanh.c
		Source/Intel/xmm_arcsincostan.c
		Source/Intel/xmm_erfgamma.c
		Source/Intel/xmm_exp.c
		Source/Intel/xmm_fma.c
		Source/Intel/xmm_log.c
		Source/Intel/xmm_misc.c
		Source/Intel/xmm_nextafter.c
		Source/Intel/xmm_power.c
		Source/Intel/xmm_remainder.c
		Source/Intel/xmm_sqrt.c

		Source/Intel/acosf.S
		Source/Intel/acoshf.S
		Source/Intel/asinf.S
		Source/Intel/asinhf.S
		Source/Intel/atan2f.S
		Source/Intel/atanf.S
		Source/Intel/atanhf.S
		Source/Intel/cbrtf.S
		Source/Intel/ceilf.S
		Source/Intel/ceill.S
		Source/Intel/ceil.S
		Source/Intel/copysign.S
		Source/Intel/coshf.S
		Source/Intel/cosh.S
		Source/Intel/e_acos.S
		Source/Intel/e_asin.S
		Source/Intel/e_atan2.S
		Source/Intel/e_cbrtl.S
		Source/Intel/e_exp.S
		Source/Intel/e_log10.S
		Source/Intel/e_log.S
		Source/Intel/e_remainder.S
		#Source/Intel/e_remquol.S
		Source/Intel/e_sqrt.S
		Source/Intel/exp2f.S
		Source/Intel/exp2.S
		Source/Intel/expf.S
		Source/Intel/expl.S
		Source/Intel/expm1f.S
		Source/Intel/expm1.S
		Source/Intel/exp.S
		Source/Intel/floorf.S
		Source/Intel/floorl.S
		Source/Intel/floor.S
		Source/Intel/fmaxfminfdim.S
		Source/Intel/fmod.S
		Source/Intel/frexp.S
		Source/Intel/fyl2x.S
		Source/Intel/hypotf.S
		Source/Intel/hypotl.S
		Source/Intel/hypot.S
		Source/Intel/ilogb.S
		Source/Intel/log10f.S
		Source/Intel/log2f.S
		Source/Intel/log2.S
		Source/Intel/logf.S
		#Source/Intel/log.S
		Source/Intel/lrintl.S
		Source/Intel/lroundf.S
		Source/Intel/lroundl.S
		Source/Intel/lround.S
		Source/Intel/modff.S
		Source/Intel/modfl.S
		Source/Intel/modf.S
		Source/Intel/nearbyintf.S
		Source/Intel/nearbyintl.S
		Source/Intel/nearbyint.S
		Source/Intel/nextafterf.S
		Source/Intel/nextafterl.S
		Source/Intel/nextafter.S
		#Source/Intel/powf.S
		Source/Intel/rintf.S
		Source/Intel/rintl.S
		Source/Intel/rint.S
		Source/Intel/roundf.S
		Source/Intel/roundl.S
		Source/Intel/round.S
		Source/Intel/s_atan.S
		Source/Intel/scalbnf.S
		Source/Intel/scalbnl.S
		Source/Intel/scalbn.S
		Source/Intel/s_cosisin.S
		Source/Intel/s_cos.S
		#Source/Intel/s_ilogb.S
		Source/Intel/sinfcosf.S
		Source/Intel/sinhf.S
		Source/Intel/sinh.S
		Source/Intel/s_log1p.S
		#Source/Intel/s_logb.S
		Source/Intel/s_rint.S
		#Source/Intel/s_significand.S
		Source/Intel/s_sin.S
		Source/Intel/s_tan.S
		Source/Intel/tanf.S
		Source/Intel/tanhf.S
		Source/Intel/tanh.S
		Source/Intel/truncf.S
		Source/Intel/truncl.S
		Source/Intel/trunc.S
	)
endif ()

# Gross hack to rename symbols in $fenv_access_off variants
set(CMAKE_AR "${CMAKE_CURRENT_SOURCE_DIR}/rename_wrapper")

if (TARGET_i386 OR TARGET_x86_64)
	add_darling_object_library(system_m_extra Source/Intel/xmm_misc.c Source/Intel/xmm_log.c Source/Intel/fmaxfminfdim.S Source/Intel/nextafter.S Source/Intel/xmm_remainder.c Source/Intel/e_remquol.S)
	set_target_properties(system_m_extra PROPERTIES COMPILE_FLAGS "-UBUILDING_FOR_CARBONCORE_LEGACY -O0 -ggdb")
else ()
	add_darling_object_library(system_m_extra Source/empty.c)
endif ()
target_compile_options(system_m_extra PRIVATE ${libm_intel_flags})
make_fat(system_m_extra)

set(DYLIB_INSTALL_NAME "/usr/lib/system/libsystem_m.dylib")
add_circular(system_m FAT
	SOURCES
		${libm_sources}
	OBJECTS
		$<TARGET_OBJECTS:system_m_extra>
	SIBLINGS
		system_c
		system_dyld
	LINK_FLAGS
		"-Wl,-alias_list,${CMAKE_CURRENT_SOURCE_DIR}/Exports/libm_Intel.a.alias -Wl,-alias_list,${CMAKE_CURRENT_SOURCE_DIR}/Exports/libmathCommonIntel.alias"
)
#set_property(TARGET system_m APPEND_STRING PROPERTY LINK_FLAGS
#	"-Wl,-alias_list,${CMAKE_CURRENT_SOURCE_DIR}/Exports/libm_Intel.a.alias -Wl,-alias_list,${CMAKE_CURRENT_SOURCE_DIR}/Exports/libmathCommonIntel.alias")
#target_link_libraries(system_m)
#make_fat(system_m)

target_compile_options(system_m_obj PRIVATE ${libm_intel_flags})
install(TARGETS system_m DESTINATION libexec/darling/usr/lib/system)

set(CMAKE_AR "${CMAKE_BINARY_DIR}/src/external/cctools-port/cctools/ar/${APPLE_TARGET_TRIPLET_PRIMARY}-ar")
set(CMAKE_RANLIB "${CMAKE_BINARY_DIR}/src/external/cctools-port/cctools/ar/${APPLE_TARGET_TRIPLET_PRIMARY}-ranlib")
add_darling_static_library(system_m_static INTEL_ONLY SOURCES ${libm_sources} $<TARGET_OBJECTS:system_m_extra>)
target_compile_options(system_m_static PRIVATE ${libm_intel_flags})
make_fat(system_m_static)

if (BUILD_TARGET_ARM64)
	add_darling_static_library(system_m_static_arm64 ARM64_ONLY SOURCES
		Source/abs.c
		Source/ARM/fma_freeBSD.c
		Source/ARM/fmaf.c
		Source/ARM/fpclassify.c
		Source/ARM/sqrt.c
		Source/ARM/sqrtf.c
	)
	if (TARGET mldr_libm_stubs)
		set(mlib_guest_stubs "${MLDR_LIBM_STUBS}")
		set_source_files_properties("${mlib_guest_stubs}" PROPERTIES GENERATED TRUE)
	else ()
		set(mlib_guest_stubs Source/ARM/jit_libm_legacy.c)
	endif ()
	add_darling_arm64_library(system_m_arm64_firstpass
		Source/exp10.c
		Source/sincos.c
		Source/ARM/acos_freeBSD.c
		Source/ARM/acosh_freeBSD.c
		Source/ARM/acoshf_freeBSD.c
		Source/ARM/asin_freeBSD.c
		Source/ARM/asinf_freeBSD.c
		Source/ARM/asinh_freeBSD.c
		Source/ARM/asinhf_freeBSD.c
		Source/ARM/atanh_freeBSD.c
		Source/ARM/atanhf_freeBSD.c
		Source/ARM/coshf_freeBSD.c
		Source/ARM/erfc.c
		Source/ARM/erfcf.c
		Source/ARM/erf.c
		Source/ARM/erff.c
		Source/ARM/expm1f_freeBSD.c
		Source/ARM/fdim.c
		Source/ARM/fdimf.c
		Source/ARM/fmod.c
		Source/ARM/fpclassify.c
		Source/ARM/log.c
		Source/ARM/fpclassifyf.c
		Source/ARM/jit_libm.c ${mlib_guest_stubs}
		Source/ARM/j0y0_freeBSD.c
		Source/ARM/j1y1_freeBSD.c
		Source/ARM/jnyn_freeBSD.c
		Source/ARM/k_expf.c
		Source/ARM/lgamma.c
		Source/ARM/lgammaf.c
		Source/ARM/log1pf_freeBSD.c
		Source/ARM/logb.c
		Source/ARM/logbf.c
		Source/ARM/modf_IncrediblySkanky.c
		Source/ARM/nan.c
		Source/ARM/nextafter.c
		Source/ARM/nextafterf.c
		Source/ARM/remainder.c
		Source/ARM/remainderf.c
		Source/ARM/remquo.c
		Source/ARM/remquof.c
		Source/ARM/signgam.c
		Source/ARM/sinhf_freeBSD.c
		Source/ARM/sqrt.c
		Source/ARM/tgamma.c
		Source/ARM/tgammaf.c
	)
	if (TARGET mldr_libm_stubs)
		add_dependencies(system_m_arm64_firstpass mldr_libm_stubs)
	endif ()
	target_include_directories(system_m_arm64_firstpass PRIVATE ${CMAKE_SOURCE_DIR}/src/startup/mldr)
	target_link_options(system_m_arm64_firstpass PRIVATE -Wl,-flat_namespace -Wl,-undefined,suppress)
endif ()
