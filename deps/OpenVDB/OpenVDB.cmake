if(BUILD_SHARED_LIBS)
    set(_build_shared ON)
    set(_build_static OFF)
else()
    set(_build_shared OFF)
    set(_build_static ON)
endif()

# get relative path of CMAKE_BINARY_DIR against root source directory
file(RELATIVE_PATH BINARY_DIR_REL  ${CMAKE_SOURCE_DIR}/.. ${CMAKE_BINARY_DIR})

if (IN_GIT_REPO)
    set(OPENVDB_DIRECTORY_FLAG --directory ${BINARY_DIR_REL}/dep_OpenVDB-prefix/src/dep_OpenVDB)
endif ()

option(DEP_OPENVDB_BUILD_VDB_PRINT "Build OpenVDB vdb_print command-line tool" ON)

Snapmaker_Orca_add_cmake_project(OpenVDB
    #  support vs2022, update to 8.2
    URL https://github.com/tamasmeszaros/openvdb/archive/a68fd58d0e2b85f01adeb8b13d7555183ab10aa5.zip 
    URL_HASH SHA256=f353e7b99bd0cbfc27ac9082de51acf32a8bc0b3e21ff9661ecca6f205ec1d81
    PATCH_COMMAND ${CMAKE_COMMAND} -E echo "Patching OpenVDB..." || true
    DEPENDS dep_TBB dep_Blosc dep_OpenEXR dep_Boost
    CMAKE_ARGS
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON 
        -DOPENVDB_BUILD_PYTHON_MODULE=OFF
        -DUSE_BLOSC=ON
        -DOPENVDB_CORE_SHARED=${_build_shared} 
        -DOPENVDB_CORE_STATIC=${_build_static}
        -DOPENVDB_ENABLE_RPATH:BOOL=OFF
        -DTBB_STATIC=${_build_static}
        -DOPENVDB_BUILD_VDB_PRINT=${DEP_OPENVDB_BUILD_VDB_PRINT}
        -DDISABLE_DEPENDENCY_VERSION_CHECKS=ON # Centos6 has old zlib
)

ExternalProject_Get_Property(dep_OpenVDB SOURCE_DIR)
# Clang (Apple/Xcode, and Clang 21 in NDK r29) rejects OpT::template eval(...) without template args
# (-Wmissing-template-arg-list-after-template-kw). Same OpenVDB sources on all arch.
# Android: NDK r29 ships Clang 21, where that warning is an error; see traps.md #13.
if (APPLE OR ANDROID)
    ExternalProject_Add_Step(dep_OpenVDB fix_template_syntax
        DEPENDEES configure
        DEPENDERS build
        # "sed -i.bak" works with both BSD sed (macOS) and GNU sed (Linux/Android build hosts).
        COMMAND bash -c "cd '${SOURCE_DIR}/openvdb/openvdb/tree' && sed -i.bak 's|OpT::template eval|OpT::eval|g' NodeManager.h && rm -f NodeManager.h.bak"
    )
endif ()

if (MSVC)
    if (${DEP_DEBUG})
        ExternalProject_Get_Property(dep_OpenVDB BINARY_DIR)
        ExternalProject_Add_Step(dep_OpenVDB build_debug
            DEPENDEES build
            DEPENDERS install
            COMMAND ${CMAKE_COMMAND} ../dep_OpenVDB -DOPENVDB_BUILD_VDB_PRINT=OFF
            COMMAND msbuild /m /P:Configuration=Debug INSTALL.vcxproj
            WORKING_DIRECTORY "${BINARY_DIR}"
        )
    endif ()
endif ()