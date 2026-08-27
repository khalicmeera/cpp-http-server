cmake_minimum_required(VERSION 3.16)

project(cpp_http_server)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra")

add_executable(server server.cpp)

target_link_libraries(server PRIVATE pthread)
