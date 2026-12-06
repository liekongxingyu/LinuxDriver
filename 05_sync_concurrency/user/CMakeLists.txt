cmake_minimum_required(VERSION 3.16)

add_executable(sync_test main.cpp)

target_compile_features(sync_test PRIVATE cxx_std_17)

target_compile_options(sync_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -O2
    -pthread
)

target_include_directories(sync_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../driver
)
