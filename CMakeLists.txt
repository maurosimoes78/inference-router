cmake_minimum_required(VERSION 3.20)

project(inference_router
  VERSION 0.1.0
  DESCRIPTION "Telemetry-aware routing proxy for local LLM inference servers"
  LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(IR_BUILD_TESTS "Build the unit and integration tests" ON)
option(IR_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(Dependencies)
include(CompilerWarnings)

add_subdirectory(src)
add_subdirectory(apps)

if(IR_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
