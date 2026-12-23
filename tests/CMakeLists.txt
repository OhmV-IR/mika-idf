# Tests that run on the PC. Not part of the firmware build. From this folder:
#   cmake --workflow --preset test
cmake_minimum_required(VERSION 3.25)
project(mika_tests CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Threads REQUIRED)
enable_testing()

set(MAIN "${CMAKE_CURRENT_LIST_DIR}/../main")
add_executable(app_tests app_tests.cpp "${MAIN}/impl/Events.cpp" "${MAIN}/impl/Services.cpp")
target_include_directories(app_tests PRIVATE "${MAIN}/include")
target_link_libraries(app_tests PRIVATE Threads::Threads)
target_compile_options(app_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>)
add_test(NAME app_tests COMMAND app_tests)
set_tests_properties(app_tests PROPERTIES TIMEOUT 60)
