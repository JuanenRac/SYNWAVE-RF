# =============================================================================
# SYNWAVE - CMakeLists.txt
# Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
# GPL-3.0-or-later - see LICENSE
# =============================================================================
cmake_minimum_required(VERSION 3.22)
project(synwave_rf VERSION 0.0.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options(/W4 /WX)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)  # std::fopen is the standard way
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

add_executable(synwave-dabmod tools/dabmod.cpp)
add_executable(test_dabmod_figures tests/test_dabmod_figures.cpp)
add_executable(test_dabmod_chain tests/test_dabmod_chain.cpp)
add_executable(test_dabmod_sfn tests/test_dabmod_sfn.cpp)
add_executable(test_dabmod_linear tests/test_dabmod_linear.cpp)
add_executable(test_dabmod_fast tests/test_dabmod_fast.cpp)
# The same without the SIMD instructions, the way of a processor that has neither SSE2 nor NEON.
add_executable(test_dabmod_scalar tests/test_dabmod_fast.cpp)
target_compile_definitions(test_dabmod_scalar PRIVATE SYNWAVE_DABMOD_NO_SIMD)
foreach(target synwave-dabmod test_dabmod_figures test_dabmod_chain test_dabmod_sfn test_dabmod_linear
               test_dabmod_fast test_dabmod_scalar)
  target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
  if(NOT MSVC)
    # The signal processing is far too slow without optimisation, also in the Debug build of the tests.
    target_compile_options(${target} PRIVATE -O2)
  endif()
endforeach()
add_test(NAME test_dabmod_figures COMMAND test_dabmod_figures)
add_test(NAME test_dabmod_chain COMMAND test_dabmod_chain)
add_test(NAME test_dabmod_sfn COMMAND test_dabmod_sfn)
add_test(NAME test_dabmod_linear COMMAND test_dabmod_linear)
add_test(NAME test_dabmod_fast COMMAND test_dabmod_fast)
add_test(NAME test_dabmod_scalar COMMAND test_dabmod_scalar)

add_executable(test_dabmod_settings tests/test_dabmod_settings.cpp)
target_include_directories(test_dabmod_settings PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_definitions(test_dabmod_settings PRIVATE SYNWAVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME test_dabmod_settings COMMAND test_dabmod_settings)
