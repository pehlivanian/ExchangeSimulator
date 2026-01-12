cmake_minimum_required(VERSION 3.22)

project(OrderBookExample)

set(CMAKE_VERBOSE_MAKEFILE ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_CXX_FLAGS "-Wall -Wextra")
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -mavx")
set(CMAKE_CXX_FLAGS_DEBUG "-g -O0 -mavx")

# gprof
if (PROFILE_RESULTS)
  SET(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -pg")
  SET(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -pg")
  SET(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -pg")
endif()

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=c++20 -pedantic -O3")
set(warnings "-Wall -Wparenthesis -Wno_unused_Variable -Wno_sign_compare")

if (NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(Boost COMPONENTS filesystem system thread chrono REQUIRED)
find_package(GTest REQUIRED)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

# Object files (libraries) - orderbook container adaptors
add_library(forwardlistadaptor OBJECT forwardlistadaptor.cpp)
add_library(priorityqueueadaptor OBJECT priorityqueueadaptor.cpp)
add_library(orderstatisticstreeadaptor OBJECT orderstatisticstreeadaptor.cpp)
add_library(orderbook OBJECT orderbook.cpp)

#######
# EXECUTABLES - Demo Application
#######
# Driver application that reads LOBSTER files and displays orderbook
add_executable(driver driver.cpp)
target_link_libraries(driver Boost::filesystem pthread)
set_target_properties(driver PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# Exchange Simulator Demo - LIVE and HISTORICAL modes
add_executable(exchange_simulator_demo exchange_simulator_example.cpp)
target_link_libraries(exchange_simulator_demo Boost::filesystem pthread)
set_target_properties(exchange_simulator_demo PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# Exchange Server - Standalone network-enabled exchange
add_executable(exchange_server exchange_server.cpp)
target_link_libraries(exchange_server Boost::filesystem pthread)
set_target_properties(exchange_server PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# STP Feed Client Example
add_executable(stp_client stp_client_example.cpp)
target_link_libraries(stp_client pthread)
set_target_properties(stp_client PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# Order Submission Client Example
add_executable(order_client order_client_example.cpp)
target_link_libraries(order_client pthread)
set_target_properties(order_client PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# Order client with async message support (receives passive fills)
add_executable(order_client_async order_client_async.cpp)
target_link_libraries(order_client_async pthread)
set_target_properties(order_client_async PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

#######
# TESTING - Order Book Tests
#######
# Set output directory for test executables
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests)

# Build order book tests
message(STATUS "Building order book tests")
add_executable(tests tests.cpp)
target_link_libraries(tests GTest::gtest GTest::gtest_main pthread)

# Passive fills unit test
add_executable(test_passive_fills_unit test_passive_fills_unit.cpp)
target_link_libraries(test_passive_fills_unit pthread)
set_target_properties(test_passive_fills_unit PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
