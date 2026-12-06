# CMake configuration for ioremap_driver kernel module (Out-of-Tree Build)
cmake_minimum_required(VERSION 3.16)

execute_process(
    COMMAND uname -r
    OUTPUT_VARIABLE KERNEL_RELEASE
    OUTPUT_STRIP_TRAILING_WHITESPACE
)

set(KDIR "/lib/modules/${KERNEL_RELEASE}/build" CACHE PATH "Kernel build source directory")

# 将编译目录与源码目录彻底隔离，所有临时文件及 .ko 均输出至构建树中的 driver/ 目录
set(DRIVER_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}")

# 自动生成 Kbuild 规则
file(WRITE "${DRIVER_OUTPUT_DIR}/Kbuild" "obj-m += ioremap_driver.o\n")

add_custom_target(driver ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/ioremap_driver.c"
            "${DRIVER_OUTPUT_DIR}/ioremap_driver.c"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/ioremap_driver.h"
            "${DRIVER_OUTPUT_DIR}/ioremap_driver.h"
    COMMAND make -C ${KDIR} M=${DRIVER_OUTPUT_DIR} modules
    WORKING_DIRECTORY ${DRIVER_OUTPUT_DIR}
    COMMENT "Building ioremap_driver kernel module in isolated build dir: ${DRIVER_OUTPUT_DIR}/ioremap_driver.ko"
    VERBATIM
)

add_custom_target(driver_clean
    COMMAND make -C ${KDIR} M=${DRIVER_OUTPUT_DIR} clean
    WORKING_DIRECTORY ${DRIVER_OUTPUT_DIR}
    COMMENT "Cleaning driver build artifacts in ${DRIVER_OUTPUT_DIR}..."
    VERBATIM
)
