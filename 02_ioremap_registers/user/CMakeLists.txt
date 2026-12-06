cmake_minimum_required(VERSION 3.16)

add_executable(vgpio_test main.cpp)

target_compile_features(vgpio_test PRIVATE cxx_std_17)

target_compile_options(vgpio_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -O2
    -pthread
)

target_include_directories(vgpio_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../driver
)
