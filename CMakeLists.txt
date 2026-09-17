cmake_minimum_required(VERSION 3.13)

include($ENV{PICO_SDK_PATH}/pico_sdk_init.cmake)

project(psram_test C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

# RP2350-PiZero uses the RP2350B chip (48 GPIOs). PICO_BOARD=pico2 assumes
# RP2350A (30 GPIOs) and will make gpio_set_function(47, ...) go
# out-of-bounds. weact_studio_rp2350b_core is a generic RP2350B board def
# that gets PICO_RP2350A/NUM_BANK0_GPIOS right; only its board macros
# (UART/I2C/SPI/LED default pins, 16MB flash) are otherwise used.
set(PICO_BOARD weact_studio_rp2350b_core CACHE STRING "Board type")

pico_sdk_init()

add_executable(psram_test
    src/psram_test.c
)

pico_enable_stdio_usb(psram_test 1)
pico_enable_stdio_uart(psram_test 0)

target_link_libraries(psram_test pico_stdlib hardware_clocks hardware_sync)

pico_add_extra_outputs(psram_test)
