cmake_minimum_required(VERSION 3.16)
project(BlockingEpollFasyncProject LANGUAGES C CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

message(STATUS "--------------------------------------------------")
message(STATUS " Project 08: Blocking/Non-Blocking, Epoll & Fasync")
message(STATUS " Target Architecture: Linux ${CMAKE_SYSTEM_NAME}")
message(STATUS "--------------------------------------------------")

add_subdirectory(user)
add_subdirectory(driver)
