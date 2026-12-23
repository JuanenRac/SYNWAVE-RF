# =============================================================================
# SYNWAVE - CMakeLists.txt
# Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
# GPL-3.0-or-later - see LICENSE
# =============================================================================
cmake_minimum_required(VERSION 3.22)
project(synwave_rf VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options(/W4 /WX)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Werror)
endif()

enable_testing()
add_executable(test_tx_permission tests/test_tx_permission.cpp)
target_include_directories(test_tx_permission PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
add_test(NAME test_tx_permission COMMAND test_tx_permission)

add_executable(test_level_chain tests/test_level_chain.cpp)
target_include_directories(test_level_chain PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_definitions(test_level_chain PRIVATE SYNWAVE_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
add_test(NAME test_level_chain COMMAND test_level_chain)

add_executable(test_level_chain_limits tests/test_level_chain_limits.cpp)
target_include_directories(test_level_chain_limits PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
add_test(NAME test_level_chain_limits COMMAND test_level_chain_limits)

add_executable(test_tx_permission_table tests/test_tx_permission_table.cpp)
target_include_directories(test_tx_permission_table PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
add_test(NAME test_tx_permission_table COMMAND test_tx_permission_table)

add_executable(test_seeded_properties tests/test_seeded_properties.cpp)
target_include_directories(test_seeded_properties PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
add_test(NAME test_seeded_properties COMMAND test_seeded_properties)
