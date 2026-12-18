option(ALDIBAS_RELEASE_TESTS "Require all release tests to be registered at configure time" OFF)
set(aldibas_strict_inventory ${ALDIBAS_RELEASE_TESTS})
if(ALDIBAS_RELEASE)
    if(NOT BUILD_TESTING)
        message(FATAL_ERROR "ALDIBAS_RELEASE requires BUILD_TESTING=ON so the release test inventory can be verified.")
    endif()
    set(aldibas_strict_inventory ON)
endif()
set(inventory_dir "${CMAKE_CURRENT_BINARY_DIR}/test-inventory")
file(MAKE_DIRECTORY "${inventory_dir}")
set(dependencies "Python: ${Python3_EXECUTABLE}\nPillow probe result: ${pillow_available}\nPillow AVIF probe result: ${pillow_avif_available}\nBUILD_TESTING: ${BUILD_TESTING}\nProbe result 0 means available; nonzero or empty means unavailable or not checked.\n")
file(WRITE "${inventory_dir}/dependencies.txt" "${dependencies}")
set(inventory_command "${CMAKE_COMMAND}"
    "-DEXPECTED_FILE=${CMAKE_CURRENT_LIST_DIR}/RequiredTests.txt"
    "-DREGISTERED_FILE=${inventory_dir}/registered.txt"
    "-DREPORT_FILE=${inventory_dir}/report.txt"
    "-DDEPENDENCY_FILE=${inventory_dir}/dependencies.txt")
if(BUILD_TESTING)
    add_test(NAME release_test_inventory COMMAND ${inventory_command} -DSTRICT=ON
        -P "${CMAKE_CURRENT_LIST_DIR}/CheckTestInventory.cmake")
    add_test(NAME test_inventory_selftest COMMAND "${CMAKE_COMMAND}"
        "-DCHECKER=${CMAKE_CURRENT_LIST_DIR}/CheckTestInventory.cmake"
        "-DWORK=${inventory_dir}/selftest" -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/TestInventoryTest.cmake")
    set_tests_properties(release_test_inventory test_inventory_selftest PROPERTIES TIMEOUT 15)
    # Rebuild test executables, including those that link aldibas_ui statically.
    get_property(build_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    set(test_binaries)
    foreach(target IN LISTS build_targets)
        get_target_property(type "${target}" TYPE)
        if(type STREQUAL "EXECUTABLE")
            list(APPEND test_binaries "${target}")
        endif()
    endforeach()
    add_custom_target(aldibas_test_binaries DEPENDS ${test_binaries})
endif()
get_property(registered DIRECTORY PROPERTY TESTS)
list(SORT registered)
string(JOIN "\n" registered_text ${registered})
file(WRITE "${inventory_dir}/registered.txt" "${registered_text}\n")
execute_process(COMMAND ${inventory_command} "-DSTRICT=${aldibas_strict_inventory}"
    -P "${CMAKE_CURRENT_LIST_DIR}/CheckTestInventory.cmake" RESULT_VARIABLE inventory_result)
if(NOT inventory_result EQUAL 0)
    message(FATAL_ERROR "Release test registration check failed; see ${inventory_dir}/report.txt")
endif()
