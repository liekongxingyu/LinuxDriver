cmake_minimum_required(VERSION 3.16)
add_executable(mt_touch_test main.cpp)
target_compile_features(mt_touch_test PRIVATE cxx_std_17)
target_compile_options(mt_touch_test PRIVATE -Wall -Wextra -Wpedantic -O2)
