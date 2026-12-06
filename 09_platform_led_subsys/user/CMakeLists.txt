cmake_minimum_required(VERSION 3.16)

add_executable(platform_led_test main.cpp)

target_compile_features(platform_led_test PRIVATE cxx_std_17)

target_compile_options(platform_led_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -O2
)
