cmake_minimum_required(VERSION 3.16)
add_executable(spi_iio_test main.cpp)
target_compile_features(spi_iio_test PRIVATE cxx_std_17)
target_compile_options(spi_iio_test PRIVATE -Wall -Wextra -Wpedantic -O2)
