cmake_minimum_required(VERSION 3.16)

add_executable(vkey_input_test main.cpp)

target_compile_features(vkey_input_test PRIVATE cxx_std_17)

target_compile_options(vkey_input_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -O2
)
