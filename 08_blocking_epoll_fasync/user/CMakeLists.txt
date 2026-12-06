cmake_minimum_required(VERSION 3.16)

add_executable(io_notify_test main.cpp)

target_compile_features(io_notify_test PRIVATE cxx_std_17)

target_compile_options(io_notify_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -O2
    -pthread
)

target_include_directories(io_notify_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../driver
)
