cmake_minimum_required(VERSION 3.16)
project(debug_mini LANGUAGES NONE)
set(CMAKE_BUILD_TYPE Release)
set(BOARD debug_mini)
set(BOARD_SEARCH_PATH "${CMAKE_CURRENT_SOURCE_DIR}/boards")
set(HPM_BUILD_TYPE flash_xip)
set(STACK_SIZE 0x3000)
set(HEAP_SIZE 0x800)
set(CONFIG_NDEBUG_CONSOLE 1)
set(CONFIG_CHERRYUSB 1)
set(CONFIG_CHERRYUSB_DEVICE 1)
set(CONFIG_USB_DEVICE 1)

# E00037 reserves the first 0x900 bytes of DLM for FGPIO aliases.
set(layout "$ENV{HPM_SDK_BASE}/soc/HPM5300/HPM5361/toolchains/gcc/flash_xip.ld")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${layout}")
file(READ "${layout}" ld)
string(REPLACE "0x00080300, LENGTH = 128K - 768" "0x00080900, LENGTH = 128K - 2304" ld "${ld}")
if(NOT ld MATCHES "0x00080900")
    message(FATAL_ERROR "Expected DLM origin 0x00080900")
endif()
set(CUSTOM_GCC_LINKER_FILE "${CMAKE_CURRENT_BINARY_DIR}/debug_mini.ld")
file(WRITE "${CUSTOM_GCC_LINKER_FILE}" "${ld}")

find_package(hpm-sdk REQUIRED HINTS $ENV{HPM_SDK_BASE})
sdk_inc($ENV{HPM_SDK_BASE}/samples/cherryusb/config)
sdk_app_inc(src src/mini src/probe)
sdk_compile_definitions(-DCONFIG_NDEBUG_CONSOLE=1 -DCONFIG_USB_DBG_LEVEL=0)
get_filename_component(repo_root "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
get_filename_component(sdk_root "$ENV{HPM_SDK_BASE}" ABSOLUTE)
sdk_compile_options(-Os
    "-ffile-prefix-map=${repo_root}/="
    "-ffile-prefix-map=${sdk_root}/=hpm_sdk/"
    "-ffile-prefix-map=${CMAKE_CURRENT_BINARY_DIR}/=build/"
)
sdk_app_src(
    src/main.c src/bridge.c src/usb.c
    src/mini/io.c src/mini/power.c src/mini/serial.c src/mini/control.c src/mini/isp.c
    src/probe/dap_bounds.c src/probe/dap_port.c
)
include(src/probe/arm.cmake)
include(src/probe/dap_interface.cmake)
