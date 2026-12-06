# CMake configuration for Project 12 kernel modules (Out-of-Tree Build)
cmake_minimum_required(VERSION 3.16)

execute_process(
    COMMAND uname -r
    OUTPUT_VARIABLE KERNEL_RELEASE
    OUTPUT_STRIP_TRAILING_WHITESPACE
)

set(KDIR "/lib/modules/${KERNEL_RELEASE}/build" CACHE PATH "Kernel build source directory")
set(DRIVER_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}")

file(WRITE "${DRIVER_OUTPUT_DIR}/Kbuild" "obj-m += vi2c_bus.o\nobj-m += i2c_regmap_sensor.o\n")

add_custom_target(driver ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/vi2c_bus.c"
            "${DRIVER_OUTPUT_DIR}/vi2c_bus.c"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/i2c_regmap_sensor.c"
            "${DRIVER_OUTPUT_DIR}/i2c_regmap_sensor.c"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/i2c_sensor_driver.h"
            "${DRIVER_OUTPUT_DIR}/i2c_sensor_driver.h"
    COMMAND make -C ${KDIR} M=${DRIVER_OUTPUT_DIR} modules
    WORKING_DIRECTORY ${DRIVER_OUTPUT_DIR}
    COMMENT "Building Project 12 modules in ${DRIVER_OUTPUT_DIR}"
    VERBATIM
)
