cmake_minimum_required(VERSION 3.20)
project(omarchy-couch VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(DEPS REQUIRED IMPORTED_TARGET sdl2 libevdev libudev json-c)

# Everything that can be exercised without input hardware lives in the library.
add_library(couchd_core STATIC
  daemon/src/ActionRouter.cpp
  daemon/src/Config.cpp
  daemon/src/IpcServer.cpp
  daemon/src/PointerController.cpp
  daemon/src/Protocol.cpp
  daemon/src/RemoteClassifier.cpp)
target_include_directories(couchd_core PUBLIC daemon/src)
target_link_libraries(couchd_core PUBLIC PkgConfig::DEPS)
target_compile_options(couchd_core PUBLIC -Wall -Wextra -Wpedantic)
target_compile_definitions(couchd_core PUBLIC COUCHD_VERSION="${PROJECT_VERSION}")

add_executable(omarchy-couchd
  daemon/src/main.cpp
  daemon/src/Daemon.cpp
  daemon/src/InputManager.cpp
  daemon/src/UinputEmitter.cpp)
target_link_libraries(omarchy-couchd PRIVATE couchd_core)
install(TARGETS omarchy-couchd RUNTIME DESTINATION bin)

include(CTest)
if(BUILD_TESTING)
  find_package(GTest REQUIRED)
  include(GoogleTest)
  add_executable(couchd_tests
    daemon/tests/test_action_router.cpp
    daemon/tests/test_config.cpp
    daemon/tests/test_ipc_server.cpp
    daemon/tests/test_pointer_controller.cpp
    daemon/tests/test_protocol.cpp
    daemon/tests/test_remote_classifier.cpp)
  target_link_libraries(couchd_tests PRIVATE couchd_core GTest::gtest_main)
  gtest_discover_tests(couchd_tests)

  # Not run by ctest: it plugs a device into the live session.
  add_executable(virtual_input tests/live/virtual_input.cpp)
  target_link_libraries(virtual_input PRIVATE PkgConfig::DEPS)

  find_program(NODE_EXECUTABLE node)
  if(NODE_EXECUTABLE)
    add_test(NAME couch_model COMMAND ${NODE_EXECUTABLE} --test ${CMAKE_SOURCE_DIR}/tests/plugin/test_couch_model.mjs)
  endif()
endif()
