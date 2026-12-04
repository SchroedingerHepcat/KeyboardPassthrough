cmake_minimum_required(VERSION 3.22)
include("${CMAKE_CURRENT_LIST_DIR}/usb-identity.cmake")

if(NOT DEFINED PICO_SDK_PATH AND DEFINED ENV{PICO_SDK_PATH})
    set(PICO_SDK_PATH "$ENV{PICO_SDK_PATH}")
endif()
if(NOT EXISTS "${PICO_SDK_PATH}/external/pico_sdk_import.cmake")
    message(FATAL_ERROR "Set PICO_SDK_PATH to the Pico SDK 2.1.1 checkout")
endif()
set(PICO_BOARD pico CACHE STRING "Pico SDK board")
include("${PICO_SDK_PATH}/external/pico_sdk_import.cmake")
project(KeyPassPico VERSION 0.1.0 LANGUAGES C CXX ASM)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
pico_sdk_init()

set(KEYPASS_UART_BAUD 115200 CACHE STRING "Hardware UART baud rate")
set(KEYPASS_UART_TX 0 CACHE STRING "UART0 TX GPIO")
set(KEYPASS_UART_RX 1 CACHE STRING "UART0 RX GPIO")
add_executable(keypass-pico src/main.cpp src/usb.cpp
    ../common/src/protocol.cpp ../common/src/endpoint.cpp)
target_include_directories(keypass-pico PRIVATE include ../common/include)
target_compile_definitions(keypass-pico PRIVATE
    KEYPASS_USB_VID=${KEYPASS_USB_VID}
    KEYPASS_USB_PID=${KEYPASS_USB_PID}
    KEYPASS_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    KEYPASS_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    KEYPASS_VERSION_PATCH=${PROJECT_VERSION_PATCH}
    KEYPASS_UART_BAUD=${KEYPASS_UART_BAUD}
    KEYPASS_UART_TX=${KEYPASS_UART_TX}
    KEYPASS_UART_RX=${KEYPASS_UART_RX})
target_link_libraries(keypass-pico PRIVATE pico_stdlib hardware_uart
    hardware_watchdog tinyusb_device tinyusb_board)
pico_enable_stdio_uart(keypass-pico 0)
pico_enable_stdio_usb(keypass-pico 0)
pico_add_extra_outputs(keypass-pico)
