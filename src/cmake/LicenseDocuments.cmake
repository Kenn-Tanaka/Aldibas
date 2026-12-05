get_filename_component(aldibas_repository "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(license_output "${CMAKE_CURRENT_BINARY_DIR}/legal")
set(license_additional_manifest)
if(ALDIBAS_RESVG_ARCHIVE)
    set(license_additional_manifest "${CMAKE_CURRENT_SOURCE_DIR}/legal/documents-resvg.json")
else()
    file(REMOVE "${license_output}/documents/RESVG-NOTICES.txt"
        "${license_output}/documents/RUST-STD-NOTICES.txt")
endif()
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/generate_copyrights.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/vendor" "${CMAKE_CURRENT_SOURCE_DIR}/vendor/SOURCE-COPYRIGHTS.txt" --check
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/generate_license_catalog.py"
    "${aldibas_repository}" "${CMAKE_CURRENT_SOURCE_DIR}/legal/documents.json" "${license_output}"
    ${license_additional_manifest}
    OUTPUT_VARIABLE license_sources COMMAND_ERROR_IS_FATAL ANY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${license_sources}
    ${license_additional_manifest}
    "${CMAKE_CURRENT_SOURCE_DIR}/legal/documents.json" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/generate_license_catalog.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/generate_copyrights.py")
# Every UI/test target already compiles Resize.rc; its include keeps the exact
# same resource catalog in all executables, without duplicate manual tables.
include_directories("${license_output}")
