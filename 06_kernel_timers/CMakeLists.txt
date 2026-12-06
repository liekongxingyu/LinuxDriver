cmake_minimum_required(VERSION 3.16)
project(KernelTimersProject LANGUAGES C CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

message(STATUS "--------------------------------------------------")
message(STATUS " Project 06: Dynamic & High-Resolution Kernel Timers")
message(STATUS " Target Architecture: Linux ${CMAKE_SYSTEM_NAME}")
message(STATUS "--------------------------------------------------")

add_subdirectory(user)
add_subdirectory(driver)
