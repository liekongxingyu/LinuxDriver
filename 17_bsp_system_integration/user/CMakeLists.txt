cmake_minimum_required(VERSION 3.16)
add_executable(bsp_diag main.cpp)
target_compile_features(bsp_diag PRIVATE cxx_std_17)
target_compile_options(bsp_diag PRIVATE -Wall -Wextra -Wpedantic -O2)
