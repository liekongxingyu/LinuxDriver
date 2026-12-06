cmake_minimum_required(VERSION 3.16)

add_executable(ktimer_test main.cpp)

target_compile_features(ktimer_test PRIVATE cxx_std_17)

target_compile_options(ktimer_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -O2
)

target_include_directories(ktimer_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../driver
)
