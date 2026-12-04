find_package(PkgConfig REQUIRED)
pkg_check_modules(EVDEV REQUIRED IMPORTED_TARGET libevdev)
pkg_check_modules(UDEV REQUIRED IMPORTED_TARGET libudev)
pkg_check_modules(SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)
find_package(tomlplusplus CONFIG REQUIRED)
find_package(nlohmann_json 3.11 CONFIG REQUIRED)
find_package(Threads REQUIRED)

add_library(keypass_platform STATIC daemon/platform.cpp daemon/serial.cpp
    daemon/discovery.cpp)
target_include_directories(keypass_platform PUBLIC daemon)
target_link_libraries(keypass_platform PUBLIC keypass_core PkgConfig::EVDEV
    PkgConfig::UDEV tomlplusplus::tomlplusplus Threads::Threads
    nlohmann_json::nlohmann_json)

add_executable(keypassd daemon/main.cpp)
target_link_libraries(keypassd PRIVATE keypass_platform PkgConfig::SYSTEMD)
option(KEYPASS_TIMING "Track aggregate local input reinjection latency" OFF)
if(KEYPASS_TIMING)
    target_compile_definitions(keypassd PRIVATE KEYPASS_TIMING)
endif()

add_library(keypass_client SHARED library/client.cpp)
target_link_libraries(keypass_client PRIVATE nlohmann_json::nlohmann_json)
target_include_directories(keypass_client PUBLIC library/include ../common/include)
set_target_properties(keypass_client PROPERTIES VERSION ${PROJECT_VERSION}
    SOVERSION 0 OUTPUT_NAME keypass-client)

add_executable(keypass cli/main.cpp cli/enrollment.cpp)
target_link_libraries(keypass PRIVATE keypass_client keypass_platform)

install(TARGETS keypass keypassd keypass_client
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES library/include/keypass/client.hpp
    ../common/include/keypass/mode.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/keypass)

if(KEYPASS_PYTHON)
    set(PYBIND11_FINDPYTHON ON)
    find_package(Python REQUIRED COMPONENTS Interpreter Development.Module)
    find_package(pybind11 CONFIG REQUIRED)
    set(KEYPASS_PYTHON_DIR
        "${CMAKE_INSTALL_LIBDIR}/python${Python_VERSION_MAJOR}.${Python_VERSION_MINOR}/site-packages"
        CACHE PATH "Installation directory for the KeyPass extension")
    pybind11_add_module(keypass_python MODULE python/bindings.cpp)
    target_link_libraries(keypass_python PRIVATE keypass_client)
    set_target_properties(keypass_python PROPERTIES OUTPUT_NAME keypass)
    install(TARGETS keypass_python LIBRARY DESTINATION ${KEYPASS_PYTHON_DIR})
    if(BUILD_TESTING AND NOT KEYPASS_SANITIZE)
        add_test(NAME host.cli-python
            COMMAND bash "${PROJECT_SOURCE_DIR}/scripts/test-control.sh"
            "$<TARGET_FILE:keypassd>" "$<TARGET_FILE:keypass>"
            "$<TARGET_FILE_DIR:keypass_python>" "${Python_EXECUTABLE}")
        set_tests_properties(host.cli-python PROPERTIES TIMEOUT 10)
    endif()
endif()

option(KEYPASS_DEVICE_TESTS "Enable isolated Linux uinput tests (requires root and udev)" OFF)
if(BUILD_TESTING AND KEYPASS_DEVICE_TESTS)
    # The fixture swaps adapter discovery only. Production keypassd never
    # receives the PTY injection hook or installs this alternate executable.
    add_executable(keypassd_input_fixture daemon/main.cpp daemon/discovery.cpp
        ../tests/pty_discovery.cpp)
    target_compile_definitions(keypassd_input_fixture PRIVATE KEYPASS_TEST_PTY_DISCOVERY)
    target_link_libraries(keypassd_input_fixture PRIVATE keypass_platform PkgConfig::SYSTEMD)
endif()
