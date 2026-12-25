# Tests that run on the PC. Not part of the firmware build. From this folder:
#   cmake --workflow --preset test
cmake_minimum_required(VERSION 3.25)
project(mika_tests CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Threads REQUIRED)
enable_testing()

set(MAIN "${CMAKE_CURRENT_LIST_DIR}/../main")
add_executable(app_tests app_tests.cpp "${MAIN}/impl/Events.cpp" "${MAIN}/impl/Services.cpp")
target_include_directories(app_tests PRIVATE "${MAIN}/include")
target_link_libraries(app_tests PRIVATE Threads::Threads)
target_compile_options(app_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>)
add_test(NAME app_tests COMMAND app_tests)

# The music library, with a card on the PC and the sample files in library_samples/
add_executable(library_tests library_tests.cpp "${MAIN}/impl/LibraryService.cpp" "${MAIN}/impl/LibraryIndex.cpp"
    "${MAIN}/impl/SongTags.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(library_tests PRIVATE "${MAIN}/include" fakes/library)
target_link_libraries(library_tests PRIVATE Threads::Threads)
target_compile_definitions(library_tests PRIVATE LIBRARY_SAMPLES="${CMAKE_CURRENT_LIST_DIR}/library_samples")
target_compile_options(library_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4$<SEMICOLON>/utf-8,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME library_tests COMMAND library_tests)
set_tests_properties(library_tests PROPERTIES TIMEOUT 300)

# The upload page: the requests, what they may do on a pretend SD card, and turning uploads on and off
add_executable(upload_tests upload_tests.cpp "${MAIN}/impl/UploadFiles.cpp" "${MAIN}/impl/UploadApi.cpp"
    "${MAIN}/impl/UploadService.cpp" "${MAIN}/impl/SongTags.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(upload_tests PRIVATE "${MAIN}/include" fakes/library)
target_link_libraries(upload_tests PRIVATE Threads::Threads)
target_compile_definitions(upload_tests PRIVATE LIBRARY_SAMPLES="${CMAKE_CURRENT_LIST_DIR}/library_samples")
target_compile_options(upload_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4$<SEMICOLON>/utf-8,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME upload_tests COMMAND upload_tests)
set_tests_properties(upload_tests PROPERTIES TIMEOUT 120)

# The upload page in a browser on the PC, see upload_host.cpp
add_executable(upload_host upload_host.cpp "${MAIN}/impl/UploadFiles.cpp" "${MAIN}/impl/UploadApi.cpp"
    "${MAIN}/impl/SongTags.cpp")
target_include_directories(upload_host PRIVATE "${MAIN}/include" fakes/library)
target_compile_definitions(upload_host PRIVATE UPLOAD_PAGE="${MAIN}/upload/upload.html")
target_compile_options(upload_host PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4$<SEMICOLON>/utf-8,-Wall>)
if(WIN32)
    target_link_libraries(upload_host PRIVATE ws2_32)
endif()

# The ESP32 crashes if a global variable's constructor uses a lock, so here locks refuse to work until main()
add_executable(startup_tests startup_tests.cpp "${MAIN}/impl/Events.cpp")
target_include_directories(startup_tests PRIVATE "${MAIN}/include")
target_link_libraries(startup_tests PRIVATE Threads::Threads)
target_compile_options(startup_tests PRIVATE
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME startup_tests COMMAND startup_tests)

add_executable(battery_tests battery_tests.cpp "${MAIN}/impl/BatteryGauge.cpp")
target_include_directories(battery_tests PRIVATE "${MAIN}/include")
target_compile_options(battery_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>)
add_test(NAME battery_tests COMMAND battery_tests)

add_executable(message_tests message_tests.cpp "${MAIN}/impl/Messages.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(message_tests PRIVATE "${MAIN}/include")
target_link_libraries(message_tests PRIVATE Threads::Threads)
target_compile_options(message_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME message_tests COMMAND message_tests)

# Settings are global variables too
add_executable(settings_tests settings_tests.cpp "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(settings_tests PRIVATE "${MAIN}/include")
target_link_libraries(settings_tests PRIVATE Threads::Threads)
target_compile_options(settings_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME settings_tests COMMAND settings_tests)

add_executable(display_tests display_tests.cpp "${MAIN}/impl/DisplayService.cpp" "${MAIN}/impl/ScreenLogic.cpp"
    "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(display_tests PRIVATE "${MAIN}/include" fakes)
target_link_libraries(display_tests PRIVATE Threads::Threads)
target_compile_options(display_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME display_tests COMMAND display_tests)

add_executable(ui_task_tests ui_task_tests.cpp "${MAIN}/impl/UiTask.cpp" "${MAIN}/impl/Messages.cpp"
    "${MAIN}/impl/DisplayService.cpp" "${MAIN}/impl/ScreenLogic.cpp" "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(ui_task_tests PRIVATE "${MAIN}/include" fakes)
target_link_libraries(ui_task_tests PRIVATE Threads::Threads)
target_compile_options(ui_task_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME ui_task_tests COMMAND ui_task_tests)

add_executable(wifi_tests wifi_tests.cpp "${MAIN}/impl/WifiService.cpp" "${MAIN}/impl/WifiLogic.cpp"
    "${MAIN}/impl/WifiNetworks.cpp" "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(wifi_tests PRIVATE "${MAIN}/include")
target_link_libraries(wifi_tests PRIVATE Threads::Threads)
target_compile_options(wifi_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME wifi_tests COMMAND wifi_tests)

set_tests_properties(app_tests startup_tests battery_tests message_tests settings_tests display_tests ui_task_tests wifi_tests PROPERTIES
    TIMEOUT 60)
