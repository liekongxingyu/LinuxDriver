cmake_minimum_required(VERSION 3.16)
project(ModernChrdevFramework LANGUAGES C CXX)

message(STATUS "--------------------------------------------------")
message(STATUS " Modern Character Device Driver & Test Suite")
message(STATUS " Target Architecture: Linux ${CMAKE_SYSTEM_NAME}")
message(STATUS "--------------------------------------------------")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# 构建用户态 C++ 测试程序
add_subdirectory(user)

# 包含内核驱动构建封装 (Kbuild)
add_subdirectory(driver)
