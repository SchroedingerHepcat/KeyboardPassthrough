add_executable(keypass_core_tests core.cpp)
target_link_libraries(keypass_core_tests PRIVATE keypass_core GTest::gmock_main)
add_test(NAME core.protocol-routing COMMAND keypass_core_tests)

if(KEYPASS_LINUX)
    add_executable(keypass_host_tests host.cpp)
    target_link_libraries(keypass_host_tests PRIVATE keypass_platform
        keypass_client GTest::gmock_main util)
    target_compile_definitions(keypass_host_tests PRIVATE
        KEYPASS_DAEMON="$<TARGET_FILE:keypassd>"
        KEYPASS_TEST_VERSION="${PROJECT_VERSION}")
    add_dependencies(keypass_host_tests keypassd)
    add_test(NAME host.serial-ipc COMMAND keypass_host_tests)
    set_tests_properties(host.serial-ipc PROPERTIES TIMEOUT 20)
endif()

if(KEYPASS_DEVICE_TESTS AND KEYPASS_LINUX)
    add_executable(keypass_input_tests input.cpp)
    target_link_libraries(keypass_input_tests PRIVATE keypass_platform
        keypass_client GTest::gmock_main util)
    add_dependencies(keypass_input_tests keypassd_input_fixture)
    add_test(NAME host.virtual-input
        COMMAND bash "${PROJECT_SOURCE_DIR}/scripts/test-virtual-input.sh"
        "$<TARGET_FILE:keypass_input_tests>" "$<TARGET_FILE:keypassd_input_fixture>")
    set_tests_properties(host.virtual-input PROPERTIES TIMEOUT 30 SKIP_RETURN_CODE 77)
endif()

add_executable(keypass_core_benchmark EXCLUDE_FROM_ALL benchmark.cpp)
target_link_libraries(keypass_core_benchmark PRIVATE keypass_core)
