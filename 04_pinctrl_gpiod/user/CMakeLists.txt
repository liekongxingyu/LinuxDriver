cmake_minimum_required(VERSION 3.16)

add_executable(gpiod_switch_test main.cpp)

target_compile_features(gpiod_switch_test PRIVATE cxx_std_17)

target_compile_options(gpiod_switch_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -O2
)

target_include_directories(gpiod_switch_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../driver
)
