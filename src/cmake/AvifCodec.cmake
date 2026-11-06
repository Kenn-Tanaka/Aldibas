# Fixed source archives; configure/build never downloads dependencies.
function(aldibas_codec_source archive digest directory)
    file(SHA512 "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${archive}" actual)
    string(TOUPPER "${actual}" actual)
    if(NOT actual STREQUAL digest)
        message(FATAL_ERROR "${archive}: source archive checksum mismatch")
    endif()
    if(NOT EXISTS "${CMAKE_CURRENT_BINARY_DIR}/vendor/${directory}")
        file(ARCHIVE_EXTRACT INPUT "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${archive}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/vendor")
    endif()
endfunction()
aldibas_codec_source(libavif-v1.4.2.tar.gz CBF31827884058ACC54D3B1FA0F2059F022691609A76E0F913981D5B8C1BE60F52069A25B61C888C09E963161D1F4C9BF692C0716AB0EE067A4CCAA4E36D9CE1 libavif-1.4.2)
aldibas_codec_source(dav1d-1.5.4.tar.gz 7EE5906640495919462B2242C44A8C3CC577FDDA52FC25257792F6DF919429D54E4A48C315A7A11759385F044F68D3D6573FD720853F447E2D8520A13693827F dav1d-1.5.4)
set(meson_archive "${CMAKE_CURRENT_SOURCE_DIR}/vendor/meson-1.9.2.tar.gz")
file(SHA512 "${meson_archive}" meson_hash)
string(TOUPPER "${meson_hash}" meson_hash)
if(NOT meson_hash STREQUAL "F639DA349527839D948100BFD3B7BEE4794EC24127F3FA0B7ADD65FCDE510DD65D45104D988411C8096B28B433628E3A1BBF04FF56E201BB998FB735DC22E835")
    message(FATAL_ERROR "Meson source archive checksum mismatch")
endif()
if(NOT EXISTS "${CMAKE_CURRENT_BINARY_DIR}/vendor/meson-1.9.2/meson.py")
    file(ARCHIVE_EXTRACT INPUT "${meson_archive}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/vendor"
        PATTERNS "meson-1.9.2/meson.py" "meson-1.9.2/mesonbuild/*" "meson-1.9.2/COPYING")
endif()
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
find_program(ALDIBAS_NINJA ninja REQUIRED)
find_program(ALDIBAS_NASM nasm REQUIRED)
include(ExternalProject)
set(dav1d_binary "${CMAKE_CURRENT_BINARY_DIR}/dav1d-build")
set(meson_command "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/build_dav1d.py" "${CMAKE_CURRENT_BINARY_DIR}/vendor/meson-1.9.2/meson.py")
file(WRITE "${dav1d_binary}-native.ini" "[binaries]\nc = '${CMAKE_C_COMPILER}'\nnasm = '${ALDIBAS_NASM}'\n")
ExternalProject_Add(aldibas_dav1d_build
    SOURCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/vendor/dav1d-1.5.4"
    BINARY_DIR "${dav1d_binary}"
    DOWNLOAD_COMMAND "" UPDATE_COMMAND "" PATCH_COMMAND ""
    CONFIGURE_COMMAND "${CMAKE_COMMAND}" -E env "NINJA=${ALDIBAS_NINJA}" ${meson_command}
        setup "${dav1d_binary}/$<CONFIG>" <SOURCE_DIR> --vsenv --backend=ninja --wrap-mode=nodownload --native-file "${dav1d_binary}-native.ini"
        --buildtype=$<IF:$<CONFIG:Debug>,debug,release> -Db_vscrt=$<IF:$<CONFIG:Debug>,mtd,mt>
        -Ddefault_library=static -Denable_tools=false -Denable_tests=false -Denable_examples=false -Denable_docs=false
    BUILD_COMMAND "${CMAKE_COMMAND}" -E env "NINJA=${ALDIBAS_NINJA}" ${meson_command} compile -C "${dav1d_binary}/$<CONFIG>" -j 4
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS "${dav1d_binary}/$<CONFIG>/src/libdav1d.a")
add_library(dav1d::dav1d STATIC IMPORTED GLOBAL)
set_target_properties(dav1d::dav1d PROPERTIES
    IMPORTED_LOCATION "${dav1d_binary}/Release/src/libdav1d.a"
    IMPORTED_LOCATION_RELEASE "${dav1d_binary}/Release/src/libdav1d.a"
    IMPORTED_LOCATION_DEBUG "${dav1d_binary}/Debug/src/libdav1d.a"
    IMPORTED_LOCATION_RELWITHDEBINFO "${dav1d_binary}/RelWithDebInfo/src/libdav1d.a"
    IMPORTED_LOCATION_MINSIZEREL "${dav1d_binary}/MinSizeRel/src/libdav1d.a"
    INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}/vendor/dav1d-1.5.4/include")
add_dependencies(dav1d::dav1d aldibas_dav1d_build)
set(AVIF_CODEC_DAV1D SYSTEM CACHE STRING "Use vendored static dav1d" FORCE)
foreach(codec AOM LIBGAV1 RAV1E SVT AVM)
    set(AVIF_CODEC_${codec} OFF CACHE STRING "No additional AV1 codecs" FORCE)
endforeach()
foreach(dependency LIBYUV LIBSHARPYUV JPEG ZLIBPNG LIBXML2)
    set(AVIF_${dependency} OFF CACHE STRING "Do not fetch unused AVIF dependencies" FORCE)
endforeach()
set(AVIF_BUILD_APPS OFF CACHE BOOL "No AVIF CLI programs" FORCE)
set(AVIF_BUILD_TESTS OFF CACHE BOOL "No upstream AVIF tests" FORCE)
set(AVIF_ENABLE_GTEST OFF CACHE BOOL "No GoogleTest fetch" FORCE)
set(AVIF_ENABLE_WERROR OFF CACHE BOOL "Do not change upstream warning policy" FORCE)
add_subdirectory("${CMAKE_CURRENT_BINARY_DIR}/vendor/libavif-1.4.2" "${CMAKE_CURRENT_BINARY_DIR}/avif-build" EXCLUDE_FROM_ALL)
