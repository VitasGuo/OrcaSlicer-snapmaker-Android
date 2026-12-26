set(_srcdir ${CMAKE_CURRENT_LIST_DIR}/mpfr)

if (MSVC)
    set(_output  ${DESTDIR}/include/mpfr.h
                 ${DESTDIR}/include/mpf2mpfr.h
                 ${DESTDIR}/lib/libmpfr-4.lib 
                 ${DESTDIR}/bin/libmpfr-4.dll)

    add_custom_command(
        OUTPUT  ${_output}
        COMMAND ${CMAKE_COMMAND} -E copy ${_srcdir}/include/mpfr.h ${DESTDIR}/include/
        COMMAND ${CMAKE_COMMAND} -E copy ${_srcdir}/include/mpf2mpfr.h ${DESTDIR}/include/
        COMMAND ${CMAKE_COMMAND} -E copy ${_srcdir}/lib/win-${DEPS_ARCH}/libmpfr-4.lib ${DESTDIR}/lib/
        COMMAND ${CMAKE_COMMAND} -E copy ${_srcdir}/lib/win-${DEPS_ARCH}/libmpfr-4.dll ${DESTDIR}/bin/
    )

    add_custom_target(dep_MPFR SOURCES ${_output})

else ()

    set(_cross_compile_arg "")
    set(_gmp_tool_env "CC=${CMAKE_C_COMPILER}" "CXX=${CMAKE_CXX_COMPILER}")
    set(_autoreconf_cmd autoreconf -f -i)
    if (CMAKE_CROSSCOMPILING)
        # TOOLCHAIN_PREFIX should be defined in the toolchain file
        set(_cross_compile_arg --host=${TOOLCHAIN_PREFIX})
    endif ()
    if (ANDROID)
        set(_gmp_tool_env "CC=${ANDROID_AUTOTOOLS_CC}" "CXX=${ANDROID_AUTOTOOLS_CXX}"
                          "AR=${CMAKE_AR}" "RANLIB=${CMAKE_RANLIB}" "STRIP=${CMAKE_STRIP}")
        # the release tarball ships a generated configure; hosts may lack autotools
        set(_autoreconf_cmd true)
        # ...but its timestamps then make `make` try to regenerate Makefile.in via automake
        # ("automake-1.17: command not found", traps.md #14). Bump the generated files in
        # dependency order instead: configure > aclocal.m4, Makefile.in > configure.
        set(_build_cmd sh -c "touch aclocal.m4 && touch configure && find . -name Makefile.in -exec touch {} + && make -j${NPROC}")
    endif ()
    if (NOT DEFINED _build_cmd)
        set(_build_cmd make -j${NPROC})
    endif ()

    ExternalProject_Add(dep_MPFR
        URL https://www.mpfr.org/mpfr-4.2.2/mpfr-4.2.2.tar.bz2
        URL_HASH SHA256=9ad62c7dc910303cd384ff8f1f4767a655124980bb6d8650fe62c815a231bb7b
        DOWNLOAD_DIR ${DEP_DOWNLOAD_DIR}/MPFR
        BUILD_IN_SOURCE ON
        CONFIGURE_COMMAND ${_autoreconf_cmd} &&
                          env ${_gmp_tool_env} "CFLAGS=${_gmp_ccflags}" "CXXFLAGS=${_gmp_ccflags}" ./configure ${_cross_compile_arg} --prefix=${DESTDIR} --enable-shared=no --enable-static=yes --with-gmp=${DESTDIR} ${_gmp_build_tgt}
        BUILD_COMMAND ${_build_cmd}
        INSTALL_COMMAND make install
        DEPENDS dep_GMP
    )
endif ()
