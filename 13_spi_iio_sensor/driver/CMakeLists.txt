cmake_minimum_required(VERSION 3.16)

execute_process(
    COMMAND uname -r
    OUTPUT_VARIABLE KERNEL_RELEASE
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
set(KDIR "/lib/modules/${KERNEL_RELEASE}/build" CACHE PATH "Kernel build source directory")
set(DRIVER_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}")
file(WRITE "${DRIVER_OUTPUT_DIR}/Kbuild" "obj-m += vspi_bus.o\nobj-m += spi_iio_imu.o\n")

add_custom_target(driver ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/vspi_bus.c" "${DRIVER_OUTPUT_DIR}/vspi_bus.c"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/spi_iio_imu.c" "${DRIVER_OUTPUT_DIR}/spi_iio_imu.c"
    COMMAND make -C ${KDIR} M=${DRIVER_OUTPUT_DIR} modules
    WORKING_DIRECTORY ${DRIVER_OUTPUT_DIR}
    VERBATIM
)
