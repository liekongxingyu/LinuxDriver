cmake_minimum_required(VERSION 3.16)
project(IoremapRegistersProject LANGUAGES C CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

message(STATUS "--------------------------------------------------")
message(STATUS " Project 02: Physical ioremap & Register Controller")
message(STATUS " Target Architecture: Linux ${CMAKE_SYSTEM_NAME}")
message(STATUS "--------------------------------------------------")

# 构建用户态 C++ 测试程序
add_subdirectory(user)

# 包含内核驱动构建封装 (Kbuild)
add_subdirectory(driver)
