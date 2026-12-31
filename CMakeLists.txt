cmake_minimum_required(VERSION 3.28)
project(remuda LANGUAGES C CXX)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "The Remuda client builds only for 64-bit Windows.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Static runtime: the client must not depend on files the game may not have.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

include(FetchContent)
# Both projects declare a minimum CMake version that CMake 4 no longer accepts.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(DOCTEST_NO_INSTALL ON)
FetchContent_Declare(minhook
  GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git GIT_TAG v1.3.4 GIT_SHALLOW ON SYSTEM)
FetchContent_Declare(doctest
  GIT_REPOSITORY https://github.com/doctest/doctest.git GIT_TAG v2.4.12 GIT_SHALLOW ON SYSTEM)
FetchContent_MakeAvailable(minhook doctest)

add_library(remuda_options INTERFACE)
target_compile_options(remuda_options INTERFACE /W4 /WX /permissive- /utf-8)
target_compile_definitions(remuda_options INTERFACE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_include_directories(remuda_options INTERFACE "${CMAKE_SOURCE_DIR}/src")

add_library(remuda_core STATIC src/core/build_id.cpp)
target_link_libraries(remuda_core PUBLIC remuda_options PRIVATE bcrypt)

add_library(remuda_client_lib STATIC
  src/client/client.cpp src/client/hook_set.cpp src/client/hook_sites.cpp src/client/log.cpp)
target_link_libraries(remuda_client_lib PUBLIC remuda_core PRIVATE minhook)

add_library(remuda_client SHARED src/client/dllmain.cpp)
target_link_libraries(remuda_client PRIVATE remuda_client_lib)

enable_testing()
add_executable(dummy_game WIN32 tests/dummy_game.cpp)
target_link_libraries(dummy_game PRIVATE remuda_options)
add_executable(remuda_tests
  tests/main.cpp tests/support.cpp tests/build_id_test.cpp tests/client_test.cpp
  tests/hook_set_test.cpp tests/hook_sites_test.cpp)
target_link_libraries(remuda_tests PRIVATE remuda_client_lib doctest::doctest)
add_dependencies(remuda_tests remuda_client dummy_game)
add_test(NAME remuda_tests COMMAND remuda_tests)

find_package(Git REQUIRED)
add_test(NAME no_game_files
  COMMAND ${CMAKE_COMMAND} -DGIT=${GIT_EXECUTABLE} -DREPO=${CMAKE_SOURCE_DIR}
          -P ${CMAKE_SOURCE_DIR}/tests/no_game_files.cmake)

add_executable(remuda-check-sites src/tools/check_sites.cpp)
target_link_libraries(remuda-check-sites PRIVATE remuda_client_lib)
add_test(NAME check_sites_rejects_another_program
  COMMAND remuda-check-sites $<TARGET_FILE:remuda-check-sites>)
set_tests_properties(check_sites_rejects_another_program PROPERTIES
  PASS_REGULAR_EXPRESSION "pre_update MISMATCH")
add_test(NAME check_sites_rejects_a_text_file
  COMMAND remuda-check-sites ${CMAKE_SOURCE_DIR}/LICENSE)
set_tests_properties(check_sites_rejects_a_text_file PROPERTIES
  PASS_REGULAR_EXPRESSION "could not be read")
