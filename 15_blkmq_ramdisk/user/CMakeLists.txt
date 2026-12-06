cmake_minimum_required(VERSION 3.16)
add_executable(vramdisk_test main.cpp)
target_compile_features(vramdisk_test PRIVATE cxx_std_17)
target_compile_options(vramdisk_test PRIVATE -Wall -Wextra -Wpedantic -O2)
