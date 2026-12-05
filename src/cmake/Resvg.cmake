# Optional development build using the pinned, locally supplied resvg source.
set(ALDIBAS_RESVG_ARCHIVE "" CACHE FILEPATH "Official resvg 0.50.0 source archive")
if(ALDIBAS_RESVG_ARCHIVE)
    if(NOT IS_ABSOLUTE "${ALDIBAS_RESVG_ARCHIVE}")
        get_filename_component(ALDIBAS_RESVG_ARCHIVE "${ALDIBAS_RESVG_ARCHIVE}"
            ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/..")
    endif()
    if(NOT EXISTS "${ALDIBAS_RESVG_ARCHIVE}")
        message(FATAL_ERROR "The resvg 0.50.0 archive is missing: ${ALDIBAS_RESVG_ARCHIVE}")
    endif()
    find_package(Git REQUIRED)
    find_program(ALDIBAS_RESVG_CARGO cargo REQUIRED)
    find_program(ALDIBAS_RESVG_RUSTC rustc REQUIRED)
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
            --linker "${CMAKE_LINKER}" --git "${GIT_EXECUTABLE}" --notices "${resvg_notices}"
            ${resvg_patches}
        DEPENDS "${ALDIBAS_RESVG_ARCHIVE}" "${ALDIBAS_RESVG_CARGO}" "${ALDIBAS_RESVG_RUSTC}"
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/build_resvg.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/generate_resvg_notices.py"
            "${resvg_notices}" ${resvg_patches}
        COMMENT "Building pinned resvg 0.50.0 offline" VERBATIM)
    add_custom_target(aldibas_resvg_build DEPENDS "${resvg_library}" "${resvg_header}" "${resvg_receipt}")
endif()
