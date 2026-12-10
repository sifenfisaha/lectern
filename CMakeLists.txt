# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.24)
project(Lectern VERSION 0.1.1 DESCRIPTION "A fast PDF reader for deep reading" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(LECTERN_BUILD_TESTS "Build the test suite" ON)
set(LECTERN_ONLY "" CACHE STRING
    "Build only these core modules (plus base and pdf) and skip the app. For isolated work on a module.")

find_package(Qt6 6.6 REQUIRED COMPONENTS Core Gui Concurrent Test)
find_package(PkgConfig REQUIRED)
qt_standard_project_setup(REQUIRES 6.6)

add_compile_options(-Wall -Wextra -Wpedantic -Wno-missing-field-initializers)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")
include(LecternModule)

if(LECTERN_BUILD_TESTS)
    enable_testing()
endif()

add_subdirectory(src/core)
if(NOT LECTERN_ONLY)
    add_subdirectory(src/app)
endif()
