# CMake version required by this project.
cmake_minimum_required(VERSION 3.20)

# Export compile commands so tools such as clangd can understand the project.
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)
set(CMAKE_C_COMPILER_FORCED TRUE)
set(CMAKE_CXX_COMPILER_FORCED TRUE)

# Device and ARM GCC settings used by the generated project.
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/target.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/gcc-arm-none-eabi.cmake)

# Project definition and supported languages.
project(Parcial_viernes C CXX ASM)
set(PROJECT_NAME Parcial_viernes)

# STM32Cube package supplies CMSIS headers and the system startup source.
set(CMSIS_ROOT "/home/mateo-marin-suarez/stm32cube_fw_f4_v1283/STM32Cube_FW_F4_V1.28.0"
    CACHE PATH "STM32CubeF4 package root")

# Select which app_*.c file is built with the shared main.c.
set(APP "integrated" CACHE STRING "Application to build")
set_property(CACHE APP PROPERTY STRINGS blinky MC01 joystick ws2812 integrated)


# Each application gets its own directory under Core.
set(APP_DIR_blinky "${CMAKE_CURRENT_SOURCE_DIR}/Core/app_0_blinky")
set(APP_DIR_MC01 "${CMAKE_CURRENT_SOURCE_DIR}/Core/app_1_MC01")
set(APP_DIR_joystick "${CMAKE_CURRENT_SOURCE_DIR}/Core/app_2_joystick")
set(APP_DIR_ws2812 "${CMAKE_CURRENT_SOURCE_DIR}/Core/app_3_ws2812")
set(APP_DIR_integrated "${CMAKE_CURRENT_SOURCE_DIR}/Core/app_4_integrated")

# Resolve the selected application directory, and catch misspelled app names.
string(STRIP "${APP}" APP)
if(APP STREQUAL "blinky")
    set(APP_DIR "${APP_DIR_blinky}")
elseif(APP STREQUAL "MC01")
    set(APP_DIR "${APP_DIR_MC01}")
elseif(APP STREQUAL "joystick")
    set(APP_DIR "${APP_DIR_joystick}")
elseif(APP STREQUAL "ws2812")
    set(APP_DIR "${APP_DIR_ws2812}")
elseif(APP STREQUAL "integrated")
    set(APP_DIR "${APP_DIR_integrated}")
else()
    message(FATAL_ERROR "Unknown APP='${APP}'. Available applications: blinky, MC01, joystick, ws2812, integrated")
endif()

# Stop early with a useful message if the external STM32Cube package is missing.
set(CMSIS_DEVICE_DIR "${CMSIS_ROOT}/Drivers/CMSIS/Device/ST/STM32F4xx")
if(NOT EXISTS "${CMSIS_DEVICE_DIR}/Source/Templates/system_stm32f4xx.c")
    message(FATAL_ERROR
        "STM32CubeF4 not found at CMSIS_ROOT='${CMSIS_ROOT}'. Set CMSIS_ROOT to the STM32CubeF4 package directory.")
endif()

# The shared entry point always builds together with exactly one application.
add_executable(${PROJECT_NAME} "${CMAKE_CURRENT_SOURCE_DIR}/Core/Src/main.c")
target_sources(${PROJECT_NAME} PRIVATE "${APP_DIR}/app.c")
message(STATUS ">>> Building APP = ${APP}")

# CMSIS system setup and STM32 HAL modules used now and by upcoming apps.
set(HAL_SRC "${CMSIS_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src")
target_sources(${PROJECT_NAME} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/Core/common/system.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Core/common/heartbeat.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Core/common/mco.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Core/common/joystick_adc.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Core/common/pong.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Core/common/oled_ssd1306.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Core/common/ws2812.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Core/common/commands.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Core/common/i2c_bus.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Core/common/rtc_sd3078.c"
    "${CMSIS_DEVICE_DIR}/Source/Templates/system_stm32f4xx.c"
    "${HAL_SRC}/stm32f4xx_hal.c"
    "${HAL_SRC}/stm32f4xx_hal_rcc.c"
    "${HAL_SRC}/stm32f4xx_hal_rcc_ex.c"
    "${HAL_SRC}/stm32f4xx_hal_gpio.c"
    "${HAL_SRC}/stm32f4xx_hal_tim.c"
    "${HAL_SRC}/stm32f4xx_hal_tim_ex.c"
    "${HAL_SRC}/stm32f4xx_hal_cortex.c"
    "${HAL_SRC}/stm32f4xx_hal_dma.c"
    "${HAL_SRC}/stm32f4xx_hal_flash.c"
    "${HAL_SRC}/stm32f4xx_hal_pwr.c"
    "${HAL_SRC}/stm32f4xx_hal_pwr_ex.c"
    "${HAL_SRC}/stm32f4xx_hal_uart.c"
    "${HAL_SRC}/stm32f4xx_hal_adc.c"
    "${HAL_SRC}/stm32f4xx_hal_adc_ex.c"
    "${HAL_SRC}/stm32f4xx_hal_i2c.c"
)

# Common compiler flags, target components, and startup/linker files.
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/flags.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/components.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/files.cmake)

# Shared and app-specific headers, plus STM32 HAL/CMSIS headers.
target_include_directories(${PROJECT_NAME} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/Core/Inc"
    "${CMAKE_CURRENT_SOURCE_DIR}/Core/common"
    "${APP_DIR}"
    "${CMSIS_ROOT}/Drivers/STM32F4xx_HAL_Driver/Inc"
    "${CMSIS_ROOT}/Drivers/CMSIS/Core/Include"
    "${CMSIS_DEVICE_DIR}/Include"
)

# Tell the HAL and CMSIS headers which MCU variant is being built.
target_compile_definitions(${PROJECT_NAME} PRIVATE STM32F411xE)
