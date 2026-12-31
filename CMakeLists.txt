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

add_library(remuda_net STATIC
  src/net/relay_client.cpp src/net/udp_socket.cpp src/net/wire.cpp)
target_link_libraries(remuda_net PUBLIC remuda_options PRIVATE ws2_32)

add_library(remuda_server_lib STATIC src/server/relay.cpp src/server/run_relay.cpp)
target_link_libraries(remuda_server_lib PUBLIC remuda_net)

add_executable(remuda-server src/server/main.cpp)
target_link_libraries(remuda-server PRIVATE remuda_server_lib bcrypt)

add_library(remuda_client_lib STATIC
  src/client/client.cpp src/client/fault_log.cpp src/client/hook_set.cpp src/client/hook_sites.cpp src/client/log.cpp src/client/packet_bridge.cpp
  src/client/host_trigger.cpp src/client/loading_guard.cpp src/client/session_bridge.cpp src/client/test_kill.cpp)
target_link_libraries(remuda_client_lib PUBLIC remuda_core remuda_net PRIVATE minhook)

add_library(remuda_client SHARED src/client/dllmain.cpp)
target_link_libraries(remuda_client PRIVATE remuda_client_lib)

add_library(remuda_launcher_lib STATIC src/launcher/game_process.cpp src/launcher/launcher.cpp)
target_link_libraries(remuda_launcher_lib PUBLIC remuda_core)

add_executable(remuda-launch src/launcher/main.cpp)
target_link_libraries(remuda-launch PRIVATE remuda_launcher_lib shell32)
add_dependencies(remuda-launch remuda_client)

enable_testing()
add_executable(dummy_game WIN32 tests/dummy_game.cpp)
target_link_libraries(dummy_game PRIVATE remuda_options)
set(TEST_PARTS build_id client fault_log hook_set hook_sites host_trigger launcher loading_guard packet_bridge relay relay_client relay_soak session_bridge test_kill udp_socket wire)
list(TRANSFORM TEST_PARTS REPLACE "(.+)" "tests/\\1_test.cpp" OUTPUT_VARIABLE TEST_FILES)
add_executable(remuda_tests tests/main.cpp tests/support.cpp tests/lossy_link.cpp ${TEST_FILES})
target_link_libraries(remuda_tests PRIVATE
  remuda_client_lib remuda_launcher_lib remuda_server_lib doctest::doctest)
add_library(fake_client SHARED tests/fake_client.cpp)
target_link_libraries(fake_client PRIVATE remuda_options)
add_dependencies(remuda_tests remuda_client dummy_game fake_client)
# One test per file, so that they can run side by side.
foreach(part IN LISTS TEST_PARTS)
  if(NOT part MATCHES "^(launcher|client)$")
    add_test(NAME ${part} COMMAND remuda_tests "--source-file=*tests?${part}_test.cpp")
  endif()
endforeach()
# These mostly wait, so they are split in two. Together they are everything.
add_test(NAME client_hosting COMMAND remuda_tests
  "--source-file=*tests?client_test.cpp" "--test-case=asked to host*")
add_test(NAME client_other COMMAND remuda_tests
  "--source-file=*tests?client_test.cpp" "--test-case-exclude=asked to host*")
add_test(NAME launcher_steps COMMAND remuda_tests
  "--source-file=*launcher_test.cpp" "--test-case=the launcher*")
add_test(NAME launcher_other COMMAND remuda_tests
  "--source-file=*launcher_test.cpp" "--test-case-exclude=the launcher*")

add_test(NAME client_locked COMMAND remuda_tests --no-skip "--test-case=locked:*")
set_tests_properties(client_locked PROPERTIES
  PASS_REGULAR_EXPRESSION "test cases: +1 \\| +1 passed")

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
add_test(NAME launcher_explains_unknown_options COMMAND remuda-launch --unknown)
set_tests_properties(launcher_explains_unknown_options PROPERTIES
  PASS_REGULAR_EXPRESSION "usage: remuda-launch")
add_test(NAME snapshot
  COMMAND powershell.exe -NoProfile -ExecutionPolicy Bypass -File ${CMAKE_SOURCE_DIR}/tests/snapshot_test.ps1)
add_test(NAME server_explains_bad_options COMMAND remuda-server --port 70000)
set_tests_properties(server_explains_bad_options PROPERTIES
  PASS_REGULAR_EXPRESSION "usage: remuda-server")
