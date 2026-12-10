project(Tcl)

# Tcl 8.5, built from src/external/tcl as /System/Library/Frameworks/Tcl.framework,
# where macOS ships it and where apps such as Hex Fiend link it.

set(FRAMEWORK_VERSION "8.5")
set(DYLIB_COMPAT_VERSION "8.5.0")
set(DYLIB_CURRENT_VERSION "8.5.19")

set(TCL_SRC ${CMAKE_SOURCE_DIR}/src/external/tcl)
set(TCL_FRAMEWORK_DIR "/System/Library/Frameworks/Tcl.framework/Versions/${FRAMEWORK_VERSION}")
set(TCL_SCRIPTS_DIR "${TCL_FRAMEWORK_DIR}/Resources/Scripts")

add_definitions(
	-DHAVE_TCL_CONFIG_H
	-DBUILD_tcl
	-DNDEBUG
)

add_compile_options(
	-Wno-unused-parameter
	-Wno-deprecated-declarations
	-Wno-deprecated-non-prototype
	-Wno-tautological-pointer-compare
)

set(tcl_generic_sources
	${TCL_SRC}/generic/regcomp.c
	${TCL_SRC}/generic/regexec.c
	${TCL_SRC}/generic/regfree.c
	${TCL_SRC}/generic/regerror.c
	${TCL_SRC}/generic/tclAlloc.c
	${TCL_SRC}/generic/tclAsync.c
	${TCL_SRC}/generic/tclBasic.c
	${TCL_SRC}/generic/tclBinary.c
	${TCL_SRC}/generic/tclCkalloc.c
	${TCL_SRC}/generic/tclClock.c
	${TCL_SRC}/generic/tclCmdAH.c
	${TCL_SRC}/generic/tclCmdIL.c
	${TCL_SRC}/generic/tclCmdMZ.c
	${TCL_SRC}/generic/tclCompCmds.c
	${TCL_SRC}/generic/tclCompExpr.c
	${TCL_SRC}/generic/tclCompile.c
	${TCL_SRC}/generic/tclConfig.c
	${TCL_SRC}/generic/tclDate.c
	${TCL_SRC}/generic/tclDictObj.c
	${TCL_SRC}/generic/tclEncoding.c
	${TCL_SRC}/generic/tclEnv.c
	${TCL_SRC}/generic/tclEvent.c
	${TCL_SRC}/generic/tclExecute.c
	${TCL_SRC}/generic/tclFCmd.c
	${TCL_SRC}/generic/tclFileName.c
	${TCL_SRC}/generic/tclGet.c
	${TCL_SRC}/generic/tclHash.c
	${TCL_SRC}/generic/tclHistory.c
	${TCL_SRC}/generic/tclIndexObj.c
	${TCL_SRC}/generic/tclInterp.c
	${TCL_SRC}/generic/tclIO.c
	${TCL_SRC}/generic/tclIOCmd.c
	${TCL_SRC}/generic/tclIORChan.c
	${TCL_SRC}/generic/tclIOGT.c
	${TCL_SRC}/generic/tclIOSock.c
	${TCL_SRC}/generic/tclIOUtil.c
	${TCL_SRC}/generic/tclLink.c
	${TCL_SRC}/generic/tclListObj.c
	${TCL_SRC}/generic/tclLiteral.c
	${TCL_SRC}/generic/tclLoad.c
	${TCL_SRC}/generic/tclMain.c
	${TCL_SRC}/generic/tclNamesp.c
	${TCL_SRC}/generic/tclNotify.c
	${TCL_SRC}/generic/tclObj.c
	${TCL_SRC}/generic/tclPanic.c
	${TCL_SRC}/generic/tclParse.c
	${TCL_SRC}/generic/tclPathObj.c
	${TCL_SRC}/generic/tclPipe.c
	${TCL_SRC}/generic/tclPkg.c
	${TCL_SRC}/generic/tclPkgConfig.c
	${TCL_SRC}/generic/tclPosixStr.c
	${TCL_SRC}/generic/tclPreserve.c
	${TCL_SRC}/generic/tclProc.c
	${TCL_SRC}/generic/tclRegexp.c
	${TCL_SRC}/generic/tclResolve.c
	${TCL_SRC}/generic/tclResult.c
	${TCL_SRC}/generic/tclScan.c
	${TCL_SRC}/generic/tclStringObj.c
	${TCL_SRC}/generic/tclStrToD.c
	${TCL_SRC}/generic/tclThread.c
	${TCL_SRC}/generic/tclThreadAlloc.c
	${TCL_SRC}/generic/tclThreadJoin.c
	${TCL_SRC}/generic/tclThreadStorage.c
	${TCL_SRC}/generic/tclStubInit.c
	${TCL_SRC}/generic/tclStubLib.c
	${TCL_SRC}/generic/tclTimer.c
	${TCL_SRC}/generic/tclTrace.c
	${TCL_SRC}/generic/tclUtf.c
	${TCL_SRC}/generic/tclUtil.c
	${TCL_SRC}/generic/tclVar.c
	${TCL_SRC}/generic/tclTomMathInterface.c
)

set(tcl_tommath_sources
	${TCL_SRC}/libtommath/bncore.c
	${TCL_SRC}/libtommath/bn_reverse.c
	${TCL_SRC}/libtommath/bn_fast_s_mp_mul_digs.c
	${TCL_SRC}/libtommath/bn_fast_s_mp_sqr.c
	${TCL_SRC}/libtommath/bn_mp_add.c
	${TCL_SRC}/libtommath/bn_mp_and.c
	${TCL_SRC}/libtommath/bn_mp_add_d.c
	${TCL_SRC}/libtommath/bn_mp_clamp.c
	${TCL_SRC}/libtommath/bn_mp_clear.c
	${TCL_SRC}/libtommath/bn_mp_clear_multi.c
	${TCL_SRC}/libtommath/bn_mp_cmp.c
	${TCL_SRC}/libtommath/bn_mp_cmp_d.c
	${TCL_SRC}/libtommath/bn_mp_cmp_mag.c
	${TCL_SRC}/libtommath/bn_mp_cnt_lsb.c
	${TCL_SRC}/libtommath/bn_mp_copy.c
	${TCL_SRC}/libtommath/bn_mp_count_bits.c
	${TCL_SRC}/libtommath/bn_mp_div.c
	${TCL_SRC}/libtommath/bn_mp_div_d.c
	${TCL_SRC}/libtommath/bn_mp_div_2.c
	${TCL_SRC}/libtommath/bn_mp_div_2d.c
	${TCL_SRC}/libtommath/bn_mp_div_3.c
	${TCL_SRC}/libtommath/bn_mp_exch.c
	${TCL_SRC}/libtommath/bn_mp_expt_d.c
	${TCL_SRC}/libtommath/bn_mp_grow.c
	${TCL_SRC}/libtommath/bn_mp_init.c
	${TCL_SRC}/libtommath/bn_mp_init_copy.c
	${TCL_SRC}/libtommath/bn_mp_init_multi.c
	${TCL_SRC}/libtommath/bn_mp_init_set.c
	${TCL_SRC}/libtommath/bn_mp_init_set_int.c
	${TCL_SRC}/libtommath/bn_mp_init_size.c
	${TCL_SRC}/libtommath/bn_mp_karatsuba_mul.c
	${TCL_SRC}/libtommath/bn_mp_karatsuba_sqr.c
	${TCL_SRC}/libtommath/bn_mp_lshd.c
	${TCL_SRC}/libtommath/bn_mp_mod.c
	${TCL_SRC}/libtommath/bn_mp_mod_2d.c
	${TCL_SRC}/libtommath/bn_mp_mul.c
	${TCL_SRC}/libtommath/bn_mp_mul_2.c
	${TCL_SRC}/libtommath/bn_mp_mul_2d.c
	${TCL_SRC}/libtommath/bn_mp_mul_d.c
	${TCL_SRC}/libtommath/bn_mp_neg.c
	${TCL_SRC}/libtommath/bn_mp_or.c
	${TCL_SRC}/libtommath/bn_mp_radix_size.c
	${TCL_SRC}/libtommath/bn_mp_radix_smap.c
	${TCL_SRC}/libtommath/bn_mp_read_radix.c
	${TCL_SRC}/libtommath/bn_mp_rshd.c
	${TCL_SRC}/libtommath/bn_mp_set.c
	${TCL_SRC}/libtommath/bn_mp_set_int.c
	${TCL_SRC}/libtommath/bn_mp_shrink.c
	${TCL_SRC}/libtommath/bn_mp_sqr.c
	${TCL_SRC}/libtommath/bn_mp_sqrt.c
	${TCL_SRC}/libtommath/bn_mp_sub.c
	${TCL_SRC}/libtommath/bn_mp_sub_d.c
	${TCL_SRC}/libtommath/bn_mp_to_unsigned_bin.c
	${TCL_SRC}/libtommath/bn_mp_to_unsigned_bin_n.c
	${TCL_SRC}/libtommath/bn_mp_toom_mul.c
	${TCL_SRC}/libtommath/bn_mp_toom_sqr.c
	${TCL_SRC}/libtommath/bn_mp_toradix_n.c
	${TCL_SRC}/libtommath/bn_mp_unsigned_bin_size.c
	${TCL_SRC}/libtommath/bn_mp_xor.c
	${TCL_SRC}/libtommath/bn_mp_zero.c
	${TCL_SRC}/libtommath/bn_s_mp_add.c
	${TCL_SRC}/libtommath/bn_s_mp_mul_digs.c
	${TCL_SRC}/libtommath/bn_s_mp_sqr.c
	${TCL_SRC}/libtommath/bn_s_mp_sub.c
)

set(tcl_unix_sources
	${TCL_SRC}/unix/tclUnixChan.c
	${TCL_SRC}/unix/tclUnixEvent.c
	${TCL_SRC}/unix/tclUnixFCmd.c
	${TCL_SRC}/unix/tclUnixFile.c
	${TCL_SRC}/unix/tclUnixPipe.c
	${TCL_SRC}/unix/tclUnixSock.c
	${TCL_SRC}/unix/tclUnixTime.c
	${TCL_SRC}/unix/tclUnixInit.c
	${TCL_SRC}/unix/tclUnixThrd.c
	${TCL_SRC}/unix/tclUnixCompat.c
	${TCL_SRC}/unix/tclUnixNotfy.c
	${TCL_SRC}/unix/tclLoadDyld.c
	${TCL_SRC}/macosx/tclMacOSXBundle.c
	${TCL_SRC}/macosx/tclMacOSXFCmd.c
	${TCL_SRC}/macosx/tclMacOSXNotify.c
)

set_source_files_properties(${TCL_SRC}/unix/tclUnixInit.c PROPERTIES
	COMPILE_DEFINITIONS "TCL_LIBRARY=\"${TCL_SCRIPTS_DIR}\";TCL_PACKAGE_PATH=\"~/Library/Tcl /Library/Tcl /System/Library/Tcl /System/Library/Tcl/8.5 ~/Library/Frameworks /Library/Frameworks /System/Library/Frameworks\""
)

set_source_files_properties(${TCL_SRC}/generic/tclPkgConfig.c PROPERTIES
	COMPILE_DEFINITIONS "CFG_INSTALL_LIBDIR=\"/usr/lib\";CFG_INSTALL_BINDIR=\"/usr/bin\";CFG_INSTALL_SCRDIR=\"${TCL_SCRIPTS_DIR}\";CFG_INSTALL_INCDIR=\"${TCL_FRAMEWORK_DIR}/Headers\";CFG_INSTALL_DOCDIR=\"/usr/share/man\";CFG_RUNTIME_LIBDIR=\"/usr/lib\";CFG_RUNTIME_BINDIR=\"/usr/bin\";CFG_RUNTIME_SCRDIR=\"${TCL_SCRIPTS_DIR}\";CFG_RUNTIME_INCDIR=\"${TCL_FRAMEWORK_DIR}/Headers\";CFG_RUNTIME_DOCDIR=\"/usr/share/man\""
)

set(tcl_sources
	${tcl_generic_sources}
	${tcl_tommath_sources}
	${tcl_unix_sources}
)

add_framework(Tcl
	FAT
	CURRENT_VERSION
	VERSION ${FRAMEWORK_VERSION}

	SOURCES ${tcl_sources}

	DEPENDENCIES
		system
		CoreFoundation
)

# Tcl's generic/tommath.h must precede the standalone LibTomMath header
# so the implementations use the TclBN_* names referenced by Tcl's stubs.
set(tcl_include_dirs
	${CMAKE_CURRENT_SOURCE_DIR}/darling
	${TCL_SRC}/generic
	${TCL_SRC}/unix
	${TCL_SRC}/libtommath
)
target_include_directories(Tcl BEFORE PRIVATE ${tcl_include_dirs})

if (BUILD_TARGET_ARM64)
	set(DYLIB_INSTALL_NAME "${TCL_FRAMEWORK_DIR}/Tcl")
	add_darling_arm64_library(Tcl_arm64 ${tcl_sources})
	target_include_directories(Tcl_arm64 BEFORE PRIVATE ${tcl_include_dirs})
	target_link_libraries(Tcl_arm64 PRIVATE system_arm64 CoreFoundation_arm64_firstpass)
endif ()

# Tcl's script library (init.tcl and friends), which Tcl_Init needs.
install(DIRECTORY ${TCL_SRC}/library/
	DESTINATION "libexec/darling${TCL_SCRIPTS_DIR}"
	PATTERN "*.in" EXCLUDE
)

