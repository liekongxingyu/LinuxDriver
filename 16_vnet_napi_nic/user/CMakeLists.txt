cmake_minimum_required(VERSION 3.16)
add_executable(vnet_test main.cpp)
target_compile_features(vnet_test PRIVATE cxx_std_17)
target_compile_options(vnet_test PRIVATE -Wall -Wextra -Wpedantic -O2)
