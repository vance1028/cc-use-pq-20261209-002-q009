cmake_minimum_required(VERSION 3.16)
project(terrain_revisit LANGUAGES CXX)

option(TERRAIN_ASAN "Enable AddressSanitizer" OFF)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(TERRAIN_ASAN)
  add_compile_options(-fsanitize=address -fno-omit-frame-pointer -fno-pie)
  add_link_options(-fsanitize=address -no-pie)
endif()
add_compile_options(-Wall -Wextra -Wpedantic)

add_library(terrain_core
  src/intake/csv.cpp
  src/intake/load.cpp
  src/model/topology.cpp
  src/model/evidence.cpp
  src/reconstruction/operator.cpp
  src/reconstruction/cg.cpp
  src/delivery/comparison.cpp
  src/delivery/quality.cpp
  src/delivery/snapshot.cpp
  src/app/workflow.cpp)
target_include_directories(terrain_core PUBLIC src)
add_executable(terrain src/app/main.cpp)
target_link_libraries(terrain PRIVATE terrain_core)

include(CTest)
if(BUILD_TESTING)
  foreach(program intake_tests numerics_tests delivery_tests)
    add_executable(${program} tests/${program}.cpp)
    target_link_libraries(${program} PRIVATE terrain_core)
    add_test(NAME ${program} COMMAND ${program})
  endforeach()
  add_test(NAME operational_grid COMMAND numerics_tests operational)
  set_tests_properties(operational_grid PROPERTIES TIMEOUT 30)
  add_test(NAME example_roundtrip COMMAND ${CMAKE_COMMAND}
    -DPROGRAM=$<TARGET_FILE:terrain> -DCASE=${CMAKE_CURRENT_SOURCE_DIR}/examples/plateau
    -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/plateau -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/roundtrip.cmake)
endif()
