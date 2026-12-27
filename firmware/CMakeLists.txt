# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
set(PICO_BOARD pico CACHE STRING "Board type")

cmake_minimum_required(VERSION 3.13)

# Initialize the SDK
include(pico_sdk_import.cmake)

if (NOT PICO_TINYUSB_PATH)
    if (DEFINED ENV{PICO_TINYUSB_PATH})
        set(PICO_TINYUSB_PATH "$ENV{PICO_TINYUSB_PATH}")
    else()
        set(PICO_TINYUSB_PATH "${CMAKE_CURRENT_LIST_DIR}/third_party/tinyusb")
    endif()
endif()
set(PICO_TINYUSB_PATH "${PICO_TINYUSB_PATH}" CACHE PATH "Path to TinyUSB")

project(beacon_atx)
pico_sdk_init()

if (NOT PICO_PLATFORM STREQUAL "rp2040")
    message(FATAL_ERROR "BeaconATX requires an RP2040 board")
endif()

# Define our executable and its source files
add_executable(
    beacon_atx
    main.c
    app.c
    controller.c
    storage.c
    web_api.c
    usb_descriptors.c
    dhserver.c
    dnserver.c
)

target_compile_definitions(beacon_atx PRIVATE
    PICO_ENABLE_USB_RESET_VIA_VENDOR_INTERFACE=1
    PICO_USB_RESET_SUPPORT_MS_OS_20_DESCRIPTOR=0
    PICO_USB_RESET_INCLUDE_DEFAULT_APP_DRIVER_CB=0
)

# Disable standard I/O to prevent USB conflicts and unrequested GPIO use.
pico_enable_stdio_usb(beacon_atx 0)
pico_enable_stdio_uart(beacon_atx 0)

# Tell CMake where to find tusb_config.h and lwipopts.h
target_include_directories(beacon_atx PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
)

# Create a dummy library for HTML content
pico_add_library(pico_httpd_content NOFLAG)

# Convert raw web files into C code automatically
pico_set_lwip_httpd_content(pico_httpd_content INTERFACE 
    ${CMAKE_CURRENT_LIST_DIR}/html/index.html
    ${CMAKE_CURRENT_LIST_DIR}/html/style.css
    ${CMAKE_CURRENT_LIST_DIR}/html/app.js
    ${CMAKE_CURRENT_LIST_DIR}/html/wallpaper.svg
)

# Link the necessary Pico SDK, TinyUSB, and lwIP libraries
target_link_libraries(beacon_atx PRIVATE
    pico_stdlib
    tinyusb_device
    tinyusb_board
    pico_lwip
    pico_lwip_http
    pico_httpd_content
    pico_usb_reset
    hardware_pwm
    hardware_flash
)

# Add extra build steps to generate UF2, BIN, etc.
pico_add_extra_outputs(beacon_atx)