cmake_minimum_required(VERSION 3.16)
project(boolean_search_labs LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")
add_compile_options(-Wall -Wextra -Wpedantic)

find_path(UTF8PROC_INCLUDE_DIR NAMES utf8proc.h)
find_library(UTF8PROC_LIBRARY NAMES utf8proc)
if(NOT UTF8PROC_INCLUDE_DIR OR NOT UTF8PROC_LIBRARY)
    message(FATAL_ERROR "Install utf8proc or set CMAKE_PREFIX_PATH to its installation directory.")
endif()
add_library(utf8proc::utf8proc UNKNOWN IMPORTED)
set_target_properties(utf8proc::utf8proc PROPERTIES
    IMPORTED_LOCATION "${UTF8PROC_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${UTF8PROC_INCLUDE_DIR}"
)

# Core libraries and the command-line application.
foreach(module IN ITEMS common compression skipping index morphology lemmatization positional
                        boolean_search ranking analysis cli)
    add_subdirectory(${module} modules/${module})
endforeach()

# The web application is optional for local CLI and unit-test builds.
set(SEARCH_BUILD_WEB AUTO CACHE STRING "Build the userver application (AUTO, ON, or OFF)")
set_property(CACHE SEARCH_BUILD_WEB PROPERTY STRINGS AUTO ON OFF)
if(SEARCH_BUILD_WEB STREQUAL "AUTO")
    find_package(userver 3.2 CONFIG QUIET COMPONENTS core)
elseif(SEARCH_BUILD_WEB STREQUAL "ON")
    find_package(userver 3.2 CONFIG REQUIRED COMPONENTS core)
elseif(NOT SEARCH_BUILD_WEB STREQUAL "OFF")
    message(FATAL_ERROR "SEARCH_BUILD_WEB must be AUTO, ON, or OFF")
endif()

set(search_has_app OFF)
if(NOT SEARCH_BUILD_WEB STREQUAL "OFF" AND TARGET userver::core)
    add_subdirectory(service modules/service)
    set(search_has_app ON)
elseif(SEARCH_BUILD_WEB STREQUAL "AUTO")
    message(STATUS "userver not found. Building without the web application.")
endif()

include(CTest)
option(SEARCH_BUILD_INTEGRATION_TESTS "Include CLI and HTTP integration tests" ${search_has_app})
if(SEARCH_BUILD_INTEGRATION_TESTS AND NOT TARGET app)
    message(FATAL_ERROR "SEARCH_BUILD_INTEGRATION_TESTS requires the app target. "
                        "Enable SEARCH_BUILD_WEB=ON with userver, or disable integration tests.")
endif()
if(BUILD_TESTING)
    if(NOT TARGET GTest::gtest_main)
        find_package(GTest CONFIG REQUIRED)
    endif()
    include(GoogleTest)
    add_subdirectory(tests)
    add_subdirectory(lemmatization/tests modules/lemmatization-tests)
    if(SEARCH_BUILD_INTEGRATION_TESTS)
        add_subdirectory(integration_tests)
    endif()
endif()
