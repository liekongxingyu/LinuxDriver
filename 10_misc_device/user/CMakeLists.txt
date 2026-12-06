cmake_minimum_required(VERSION 3.16)

add_executable(misc_beeper_test main.cpp)

target_compile_features(misc_beeper_test PRIVATE cxx_std_17)

target_compile_options(misc_beeper_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -O2
)

target_include_directories(misc_beeper_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../driver
)
