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

# The messages and the connection are in the server repository, and both programs use the same code.
set(REMUDA_SERVER_DIR "${CMAKE_SOURCE_DIR}/../remuda-server" CACHE PATH "The folder of remuda-server")
add_subdirectory(${REMUDA_SERVER_DIR} remuda-server EXCLUDE_FROM_ALL)

add_library(remuda_engine STATIC
  src/engine/build_id.cpp
  src/engine/crash_log.cpp
  src/engine/game_link.cpp
  src/engine/hook_set.cpp
  src/engine/hook_sites.cpp
  src/engine/log.cpp
  src/engine/save_guard.cpp
  src/engine/script_rules.cpp
  src/engine/world_start.cpp
  src/module/module.cpp
  src/module/module_state.cpp
  src/module/start_options.cpp
  src/net/server_link.cpp
  src/session/loading_guard.cpp
  src/session/session_bridge.cpp
  src/session/session_link.cpp
  src/session/session_start.cpp)
target_include_directories(remuda_engine PUBLIC src)
target_link_libraries(remuda_engine PUBLIC minhook bcrypt user32 remuda_net)
remuda_options(remuda_engine)

add_library(remuda_game SHARED src/module/dllmain.cpp)
target_link_libraries(remuda_game PRIVATE remuda_engine)
remuda_options(remuda_game)

add_library(remuda_launcher STATIC src/launcher/json_lines.cpp src/launcher/launcher.cpp src/launcher/server_query.cpp)
target_link_libraries(remuda_launcher PUBLIC remuda_engine shell32 user32)
remuda_options(remuda_launcher)

add_executable(remuda-launch src/launcher/main.cpp)
target_link_libraries(remuda-launch PRIVATE remuda_launcher)
add_dependencies(remuda-launch remuda_game)
remuda_options(remuda-launch)

add_executable(remuda-check-sites src/tools/check_sites.cpp)
target_link_libraries(remuda-check-sites PRIVATE remuda_engine)
remuda_options(remuda-check-sites)

enable_testing()

add_executable(dummy_game tests/dummy_game.cpp)
target_link_libraries(dummy_game PRIVATE user32)
remuda_options(dummy_game)
add_library(false_module SHARED tests/false_module.cpp)
target_link_libraries(false_module PRIVATE remuda_engine)
remuda_options(false_module)

add_executable(remuda-tests
  tests/main.cpp
  tests/build_id_test.cpp
  tests/crash_log_test.cpp
  tests/game_link_test.cpp
  tests/hook_set_test.cpp
  tests/hook_sites_test.cpp
  tests/json_lines_test.cpp
  tests/launcher_test.cpp
  tests/loading_guard_test.cpp
  tests/module_test.cpp
  tests/script_rules_test.cpp
  tests/server_link_test.cpp
  tests/session_bridge_test.cpp
  tests/session_start_test.cpp
  tests/world_start_test.cpp)
target_link_libraries(remuda-tests PRIVATE remuda_launcher doctest::doctest)
remuda_options(remuda-tests)
add_dependencies(remuda-tests dummy_game false_module remuda_game)
# Each test file is its own test, so that they can run at the same time.
foreach(suite build_id crash_log game_link hook_set hook_sites json_lines launcher loading_guard module script_rules server_link session_bridge session_start world_start)
  add_test(NAME ${suite} COMMAND remuda-tests "--source-file=*${suite}_test.cpp")
endforeach()

add_test(NAME no-game-files
  COMMAND ${CMAKE_COMMAND} -DREPO=${CMAKE_SOURCE_DIR} -P ${CMAKE_SOURCE_DIR}/tests/no_game_files.cmake)

# The rules of the launcher window are JavaScript. They need Node.js, but the build does not.
find_program(NODE node)
if(NODE)
  add_test(NAME launcher-window COMMAND ${NODE} --test ${CMAKE_SOURCE_DIR}/launcher/tests/launch.test.mjs)
endif()
