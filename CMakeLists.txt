cmake_minimum_required(VERSION 3.25)
project(remuda_client LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

include(FetchContent)
set(FETCHCONTENT_UPDATES_DISCONNECTED ON)
FetchContent_Declare(minhook GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git GIT_TAG v1.3.4 GIT_SHALLOW ON)
FetchContent_Declare(doctest GIT_REPOSITORY https://github.com/doctest/doctest.git GIT_TAG v2.4.12 GIT_SHALLOW ON)
set(DOCTEST_WITH_TESTS OFF CACHE BOOL "" FORCE)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
FetchContent_MakeAvailable(minhook doctest)

function(remuda_options target)
  target_compile_definitions(${target} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_compile_options(${target} PRIVATE /W4 /WX /utf-8 /permissive-)
endfunction()

add_library(remuda_engine STATIC
  src/engine/build_id.cpp
  src/engine/hook_set.cpp
  src/engine/hook_sites.cpp
  src/engine/log.cpp
  src/engine/save_guard.cpp
  src/module/module.cpp)
target_include_directories(remuda_engine PUBLIC src)
target_link_libraries(remuda_engine PUBLIC minhook bcrypt)
remuda_options(remuda_engine)

add_library(remuda_game SHARED src/module/dllmain.cpp)
target_link_libraries(remuda_game PRIVATE remuda_engine)
remuda_options(remuda_game)

add_executable(remuda-check-sites src/tools/check_sites.cpp)
target_link_libraries(remuda-check-sites PRIVATE remuda_engine)
remuda_options(remuda-check-sites)

enable_testing()

add_executable(remuda-tests
  tests/main.cpp
  tests/build_id_test.cpp
  tests/hook_set_test.cpp
  tests/hook_sites_test.cpp
  tests/module_test.cpp)
target_link_libraries(remuda-tests PRIVATE remuda_engine doctest::doctest)
remuda_options(remuda-tests)
# Each test file is its own test, so that they can run at the same time.
foreach(suite build_id hook_set hook_sites module)
  add_test(NAME ${suite} COMMAND remuda-tests "--source-file=*${suite}_test.cpp")
endforeach()

add_test(NAME no-game-files
  COMMAND ${CMAKE_COMMAND} -DREPO=${CMAKE_SOURCE_DIR} -P ${CMAKE_SOURCE_DIR}/tests/no_game_files.cmake)
