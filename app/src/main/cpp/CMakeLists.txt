cmake_minimum_required(VERSION 3.22.1)
project(pocket_aerotune LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(pocket_aerotune SHARED
    native_bridge.cpp
)

target_include_directories(pocket_aerotune PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core
    ${CMAKE_CURRENT_SOURCE_DIR}/aeroscope
)

# Ensure 16 KB ELF page alignment compatibility across Android 8 ~ Android 16+ devices
target_link_options(pocket_aerotune PRIVATE "-Wl,-z,max-page-size=16384")

find_library(log-lib log)
target_link_libraries(pocket_aerotune
    ${log-lib}
)
