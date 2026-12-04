cmake_minimum_required(VERSION 3.22)
project(KeyPass VERSION 0.1.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CTest)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
add_compile_options(-Wall -Wextra -Wpedantic)

option(KEYPASS_LINUX "Build Linux daemon and control APIs" ON)
option(KEYPASS_PYTHON "Build the pybind11 module" ON)
option(KEYPASS_SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(KEYPASS_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

add_library(keypass_core STATIC common/src/protocol.cpp common/src/endpoint.cpp
    common/src/router.cpp)
target_include_directories(keypass_core PUBLIC common/include)
target_compile_definitions(keypass_core PRIVATE
    KEYPASS_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    KEYPASS_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    KEYPASS_VERSION_PATCH=${PROJECT_VERSION_PATCH})

if(KEYPASS_LINUX)
    add_subdirectory(linux)
endif()
if(BUILD_TESTING)
    find_package(GTest REQUIRED)
    add_subdirectory(tests)
endif()

if(KEYPASS_LINUX)
    set(KEYPASS_SYSTEMD_DIR "${CMAKE_INSTALL_LIBDIR}/systemd/system"
        CACHE PATH "systemd service destination")
    set(KEYPASS_UDEV_DIR "${CMAKE_INSTALL_LIBDIR}/udev/rules.d"
        CACHE PATH "udev rules destination")
    install(FILES systemd/keypass.service DESTINATION ${KEYPASS_SYSTEMD_DIR})
    install(FILES systemd/sysusers.conf DESTINATION ${CMAKE_INSTALL_LIBDIR}/sysusers.d
        RENAME keypass.conf)
    install(FILES systemd/modules-load.conf DESTINATION
        ${CMAKE_INSTALL_LIBDIR}/modules-load.d RENAME keypass.conf)
    install(FILES udev/70-keypass.rules DESTINATION ${KEYPASS_UDEV_DIR})
    install(FILES config/keypass.toml README.md CHANGELOG.md
        DESTINATION ${CMAKE_INSTALL_DOCDIR})
    install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/keypass)
endif()
