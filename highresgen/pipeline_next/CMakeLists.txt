cmake_minimum_required(VERSION 3.20)

project(HighResPipelineNext LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

enable_testing()

add_subdirectory(core)
add_subdirectory(batching)
