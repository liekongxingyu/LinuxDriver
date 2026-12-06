cmake_minimum_required(VERSION 3.16)

add_executable(dt_vgpio_test main.cpp)

target_compile_features(dt_vgpio_test PRIVATE cxx_std_17)

target_compile_options(dt_vgpio_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -O2
)

target_include_directories(dt_vgpio_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../driver
)
