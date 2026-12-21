cmake_minimum_required(VERSION 3.16)

project(bitpress VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(bitpress INTERFACE)
target_include_directories(bitpress
    INTERFACE
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:include>")

target_sources(bitpress INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include/bitpress/bitpress.hpp>")

option(BITPRESS_BUILD_EXAMPLES "Build Bitpress demo and example executables" ON)

if(BITPRESS_BUILD_EXAMPLES)
    add_executable(bitpress_demo src/main.cpp)
    target_link_libraries(bitpress_demo PRIVATE bitpress)

    foreach(example_name basic_roundtrip sensor_telemetry edge_cases_and_safety)
        add_executable(${example_name} "examples/${example_name}.cpp")
        target_link_libraries(${example_name} PRIVATE bitpress)
    endforeach()
endif()
