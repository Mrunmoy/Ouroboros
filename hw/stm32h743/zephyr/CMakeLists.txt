cmake_minimum_required(VERSION 3.20.0)

set(BOARD_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(ouroboros_h743_zephyr)

target_sources(app PRIVATE src/main.cpp)
target_include_directories(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../../include)
target_compile_options(app PRIVATE -fno-exceptions -fno-rtti -fno-threadsafe-statics)

set(STM32_CUBE /home/mrumoy/STM32Cube/Repository/STM32Cube_FW_H7_V1.13.0)
zephyr_include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)
zephyr_include_directories(${STM32_CUBE}/Drivers/CMSIS/Device/ST/STM32H7xx/Include)
zephyr_include_directories(${STM32_CUBE}/Drivers/STM32H7xx_HAL_Driver/Inc)
zephyr_compile_definitions(STM32H743xx)

set(CUBE_LL_UTILS ${STM32_CUBE}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_ll_utils.c)
set(CUBE_SYSTEM ${STM32_CUBE}/Drivers/CMSIS/Device/ST/STM32H7xx/Source/Templates/system_stm32h7xx.c)
target_sources(app PRIVATE ${CUBE_LL_UTILS} ${CUBE_SYSTEM})
set_source_files_properties(${CUBE_LL_UTILS} ${CUBE_SYSTEM} PROPERTIES COMPILE_OPTIONS "-w")
