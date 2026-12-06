cmake_minimum_required(VERSION 3.16)

add_executable(i2c_sensor_test main.cpp)

target_compile_features(i2c_sensor_test PRIVATE cxx_std_17)

target_compile_options(i2c_sensor_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -O2
)

target_include_directories(i2c_sensor_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../driver
)
