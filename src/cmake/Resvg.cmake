# Official release configuration (resvg static build); optional in local C++ development builds.
option(ALDIBAS_RELEASE "Require full release dependencies including resvg and all release tests" OFF)
set(ALDIBAS_RESVG_ARCHIVE "" CACHE FILEPATH "Official resvg 0.50.0 source archive")
set(aldibas_bundled_resvg_archive "${CMAKE_CURRENT_SOURCE_DIR}/vendor/resvg-0.50.0-offline.tar.xz")
if(ALDIBAS_RELEASE AND NOT ALDIBAS_RESVG_ARCHIVE AND EXISTS "${aldibas_bundled_resvg_archive}")
    set(ALDIBAS_RESVG_ARCHIVE "${aldibas_bundled_resvg_archive}" CACHE FILEPATH "Official resvg 0.50.0 source archive" FORCE)
endif()
if(ALDIBAS_RELEASE AND NOT ALDIBAS_RESVG_ARCHIVE)
    message(FATAL_ERROR "ALDIBAS_RELEASE requires ALDIBAS_RESVG_ARCHIVE for the official release configuration.")
endif()
if(ALDIBAS_RESVG_ARCHIVE)
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    if(NOT IS_ABSOLUTE "${ALDIBAS_RESVG_ARCHIVE}")
        get_filename_component(ALDIBAS_RESVG_ARCHIVE "${ALDIBAS_RESVG_ARCHIVE}"
            ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/..")
    endif()
    if(NOT EXISTS "${ALDIBAS_RESVG_ARCHIVE}")
        message(FATAL_ERROR "The resvg 0.50.0 archive is missing: ${ALDIBAS_RESVG_ARCHIVE}")
    endif()
    find_package(Git REQUIRED)
    find_program(ALDIBAS_RESVG_CARGO cargo
        HINTS "$ENV{LOCALAPPDATA}/Aldibas/rust-1.85.1/cargo/bin"
        REQUIRED)
    find_program(ALDIBAS_RESVG_RUSTC rustc
        HINTS "$ENV{LOCALAPPDATA}/Aldibas/rust-1.85.1/rustc/bin"
        REQUIRED)
    set(resvg_linker "${CMAKE_LINKER}")
    if(NOT resvg_linker AND CMAKE_CXX_COMPILER)
        get_filename_component(resvg_compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
        if(EXISTS "${resvg_compiler_dir}/link.exe")
            set(resvg_linker "${resvg_compiler_dir}/link.exe")
        endif()
    endif()
    if(NOT resvg_linker)
        find_program(resvg_linker link REQUIRED)
    endif()
    set(resvg_output "${CMAKE_CURRENT_BINARY_DIR}/resvg")
    set(resvg_library "${resvg_output}/resvg.lib")
    set(resvg_header "${resvg_output}/include/resvg.h")
    set(resvg_receipt "${resvg_output}/resvg-build.json")
    set(resvg_patches "${CMAKE_CURRENT_SOURCE_DIR}/vendor/resvg-0.50.0-shadow.patch"
        "${CMAKE_CURRENT_SOURCE_DIR}/vendor/resvg-0.50.0-diagnostics.patch")
    set(resvg_notices "${CMAKE_CURRENT_SOURCE_DIR}/vendor/RESVG-NOTICES.txt")
    add_custom_command(OUTPUT "${resvg_library}" "${resvg_header}" "${resvg_receipt}"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/build_resvg.py"
            --archive "${ALDIBAS_RESVG_ARCHIVE}" --output "${resvg_output}"
            --cargo "${ALDIBAS_RESVG_CARGO}" --rustc "${ALDIBAS_RESVG_RUSTC}"
            --linker "${resvg_linker}" --git "${GIT_EXECUTABLE}" --notices "${resvg_notices}"
            ${resvg_patches}
        DEPENDS "${ALDIBAS_RESVG_ARCHIVE}" "${ALDIBAS_RESVG_CARGO}" "${ALDIBAS_RESVG_RUSTC}"
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/build_resvg.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/generate_resvg_notices.py"
            "${resvg_notices}" ${resvg_patches}
        COMMENT "Building pinned resvg 0.50.0 offline" VERBATIM)
    add_custom_target(aldibas_resvg_build DEPENDS "${resvg_library}" "${resvg_header}" "${resvg_receipt}")
endif()
