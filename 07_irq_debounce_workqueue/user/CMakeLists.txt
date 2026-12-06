cmake_minimum_required(VERSION 3.16)

add_executable(irq_key_test main.cpp)

target_compile_features(irq_key_test PRIVATE cxx_std_17)

target_compile_options(irq_key_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -O2
)

target_include_directories(irq_key_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../driver
)
