cmake_minimum_required(VERSION 3.13)

# ── pico-sdk setup ────────────────────────────────────────────────────
# Set PICO_SDK_PATH in your environment, or pass via -DPICO_SDK_PATH=...
#
#   export PICO_SDK_PATH=/path/to/pico-sdk
#   mkdir build && cd build
#   cmake .. -DPICO_SDK_PATH=/path/to/pico-sdk
#   make -j4

if(NOT PICO_SDK_PATH)
    if(DEFINED ENV{PICO_SDK_PATH})
        set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
    else()
        message(FATAL_ERROR "PICO_SDK_PATH not set. Pass -DPICO_SDK_PATH=... or set the environment variable.")
    endif()
endif()

include(${PICO_SDK_PATH}/pico_sdk_init.cmake)

project(onewire-slave C CXX ASM)

# Initialise the SDK
pico_sdk_init()

# ── firmware binary ───────────────────────────────────────────────────
add_executable(onewire_slave
    main.c
    onewire_slave.c
)

target_include_directories(onewire_slave PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# Link standard SDK libraries
target_link_libraries(onewire_slave
    pico_stdlib
    hardware_gpio
)

# Generate .uf2, .elf, .bin, .hex
pico_add_extra_outputs(onewire_slave)

# ── stdio (UART only; USB needs TinyUSB submodule) ────────────────────
pico_enable_stdio_usb(onewire_slave 0)
pico_enable_stdio_uart(onewire_slave 1)
