cmake_minimum_required(VERSION 3.13)

# Pull in Pico SDK (accepts -DPICO_SDK_PATH=... or env var)
if(DEFINED PICO_SDK_PATH)
    # Already set via -D flag
elseif(DEFINED ENV{PICO_SDK_PATH})
    set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
else()
    set(PICO_SDK_PATH "${CMAKE_CURRENT_SOURCE_DIR}/deps/pico-sdk")
endif()
include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(fugue C CXX ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

# Initialize the Pico SDK
pico_sdk_init()

# Path to ComputerCard library
if(DEFINED COMPUTER_CARD_PATH)
    set(COMPUTER_CARD_DIR ${COMPUTER_CARD_PATH})
elseif(DEFINED ENV{COMPUTER_CARD_PATH})
    set(COMPUTER_CARD_DIR $ENV{COMPUTER_CARD_PATH})
else()
    set(COMPUTER_CARD_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps/ComputerCard")
endif()

add_executable(fugue
    main.cpp
    usb_descriptors.c
)

target_include_directories(fugue PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${COMPUTER_CARD_DIR}
)

# Compiler warnings
target_compile_options(fugue PRIVATE
    -Wdouble-promotion
    -Wfloat-conversion
)

# Report memory usage
target_link_options(fugue PRIVATE -Wl,--print-memory-usage)

# XOSC startup delay for board compatibility
target_compile_definitions(fugue PRIVATE PICO_XOSC_STARTUP_DELAY_MULTIPLIER=64)

# Pico hardware + USB MIDI libraries
target_link_libraries(fugue
    pico_stdlib
    pico_multicore
    pico_unique_id
    hardware_adc
    hardware_clocks
    hardware_dma
    hardware_flash
    hardware_gpio
    hardware_i2c
    hardware_irq
    hardware_pwm
    hardware_spi
    tinyusb_device
    tinyusb_board
)

# Disable USB stdio (ComputerCard manages USB)
pico_enable_stdio_usb(fugue 0)

# Generate UF2 output for drag-and-drop programming
pico_add_extra_outputs(fugue)
