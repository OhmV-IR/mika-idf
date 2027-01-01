# Tests that run on the PC. Not part of the firmware build. From this folder:
#   cmake --workflow --preset test
cmake_minimum_required(VERSION 3.25)
project(mika_tests C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Threads REQUIRED)
enable_testing()

set(MAIN "${CMAKE_CURRENT_LIST_DIR}/../main")

# The options of the firmware, with their defaults and not what sdkconfig says, so that everything is on. As in the
# firmware, every file starts with Features.h
include("${MAIN}/features.cmake")
mika_config_header("${CMAKE_CURRENT_BINARY_DIR}/config")
include_directories("${CMAKE_CURRENT_BINARY_DIR}/config")
add_compile_options("$<IF:$<CXX_COMPILER_ID:MSVC>,/FI${MAIN}/include/Features.h,SHELL:-include ${MAIN}/include/Features.h>")

add_executable(bench_tests bench_tests.cpp "${MAIN}/impl/BenchLogic.cpp")
target_include_directories(bench_tests PRIVATE "${MAIN}/include")
target_link_libraries(bench_tests PRIVATE Threads::Threads)
target_compile_options(bench_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME bench_tests COMMAND bench_tests)
set_tests_properties(bench_tests PROPERTIES TIMEOUT 60)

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

# Album covers: the picture decoders and the cover service, with a card on the PC and the files in cover_samples/
add_executable(cover_tests cover_tests.cpp "${MAIN}/impl/CoverService.cpp" "${MAIN}/impl/PictureDecoder.cpp"
    "${MAIN}/impl/JpegDecoder.cpp" "${MAIN}/impl/PngDecoder.cpp" "${MAIN}/impl/SongTags.cpp"
    "${MAIN}/impl/LibraryService.cpp" "${MAIN}/impl/LibraryIndex.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(cover_tests PRIVATE "${MAIN}/include" fakes/library)
target_link_libraries(cover_tests PRIVATE Threads::Threads)
target_compile_definitions(cover_tests PRIVATE COVER_SAMPLES="${CMAKE_CURRENT_LIST_DIR}/cover_samples"
    LIBRARY_SAMPLES="${CMAKE_CURRENT_LIST_DIR}/library_samples")
target_compile_options(cover_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4$<SEMICOLON>/utf-8,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
# Without these, a container of MSVC allocates where it cannot fail, so running out of memory would end the program
if(MSVC)
    target_compile_definitions(cover_tests PRIVATE _ITERATOR_DEBUG_LEVEL=0)
endif()
add_test(NAME cover_tests COMMAND cover_tests)
set_tests_properties(cover_tests PROPERTIES TIMEOUT 300)

# The upload page: the requests, what they may do on a pretend SD card, and turning uploads on and off
add_executable(upload_tests upload_tests.cpp "${MAIN}/impl/UploadFiles.cpp" "${MAIN}/impl/UploadApi.cpp" "${MAIN}/impl/WebRequest.cpp"
    "${MAIN}/impl/UploadService.cpp" "${MAIN}/impl/SongTags.cpp" "${MAIN}/impl/RadioStations.cpp"
    "${MAIN}/impl/Events.cpp" "${MAIN}/impl/CalendarLogic.cpp" fakes/radio_list.cpp fakes/calendar.cpp)
target_include_directories(upload_tests PRIVATE "${MAIN}/include" fakes/library)
target_link_libraries(upload_tests PRIVATE Threads::Threads)
target_compile_definitions(upload_tests PRIVATE LIBRARY_SAMPLES="${CMAKE_CURRENT_LIST_DIR}/library_samples"
    UPLOAD_IDLE_SECONDS=5)
target_compile_options(upload_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4$<SEMICOLON>/utf-8,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME upload_tests COMMAND upload_tests)
set_tests_properties(upload_tests PROPERTIES TIMEOUT 120)

# The upload page in a browser on the PC, see upload_host.cpp
add_executable(upload_host upload_host.cpp "${MAIN}/impl/UploadFiles.cpp" "${MAIN}/impl/UploadApi.cpp" "${MAIN}/impl/WebRequest.cpp"
    "${MAIN}/impl/SongTags.cpp" "${MAIN}/impl/RadioStations.cpp"
    "${MAIN}/impl/CalendarLogic.cpp" fakes/radio_list.cpp fakes/calendar.cpp)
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

add_executable(input_tests input_tests.cpp "${MAIN}/impl/InputService.cpp" "${MAIN}/impl/ButtonGestures.cpp"
    "${MAIN}/impl/DisplayService.cpp" "${MAIN}/impl/ScreenLogic.cpp" "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(input_tests PRIVATE "${MAIN}/include" fakes)
target_link_libraries(input_tests PRIVATE Threads::Threads)
target_compile_options(input_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME input_tests COMMAND input_tests)
set_tests_properties(input_tests PROPERTIES TIMEOUT 120)

add_executable(power_tests power_tests.cpp "${MAIN}/impl/PowerService.cpp" "${MAIN}/impl/BatteryGauge.cpp"
    "${MAIN}/impl/BatteryGuard.cpp" "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(power_tests PRIVATE "${MAIN}/include" fakes/library)
target_link_libraries(power_tests PRIVATE Threads::Threads)
target_compile_options(power_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME power_tests COMMAND power_tests)
set_tests_properties(power_tests PROPERTIES TIMEOUT 120)

add_executable(power_board_tests power_board_tests.cpp "${MAIN}/impl/PowerBoard.cpp")
target_include_directories(power_board_tests PRIVATE fakes/power_board "${MAIN}/include")
target_compile_options(power_board_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>)
add_test(NAME power_board_tests COMMAND power_board_tests)
set_tests_properties(power_board_tests PROPERTIES TIMEOUT 30)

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
target_include_directories(ui_task_tests PRIVATE "${MAIN}/include" fakes fakes/library)
target_link_libraries(ui_task_tests PRIVATE Threads::Threads)
target_compile_options(ui_task_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME ui_task_tests COMMAND ui_task_tests)

add_executable(audio_tests audio_tests.cpp "${MAIN}/impl/AudioService.cpp" "${MAIN}/impl/AudioEngine.cpp"
    "${MAIN}/impl/TestSound.cpp" "${MAIN}/impl/AlarmSound.cpp" "${MAIN}/impl/Messages.cpp" "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(audio_tests PRIVATE "${MAIN}/include" fakes)
target_link_libraries(audio_tests PRIVATE Threads::Threads)
target_compile_options(audio_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME audio_tests COMMAND audio_tests)

# The firmware of the Bluetooth chip: the messages between it and Mika, the change of sample rate, and what it decides
set(BLUETOOTH "${CMAKE_CURRENT_LIST_DIR}/../bluetooth/main")
set(BLUETOOTH_LINK "${CMAKE_CURRENT_LIST_DIR}/../components/BluetoothLink")
add_executable(bluetooth_chip_tests bluetooth_chip_tests.cpp "${BLUETOOTH}/ChipLogic.cpp" "${BLUETOOTH}/Retimer.cpp"
    "${BLUETOOTH_LINK}/BluetoothLink.cpp")
target_include_directories(bluetooth_chip_tests PRIVATE "${BLUETOOTH}" "${BLUETOOTH_LINK}")
target_compile_options(bluetooth_chip_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>)
add_test(NAME bluetooth_chip_tests COMMAND bluetooth_chip_tests)
set_tests_properties(bluetooth_chip_tests PROPERTIES TIMEOUT 120)

# Mika's side of it, together with the logic of the chip
add_executable(bluetooth_tests bluetooth_tests.cpp "${MAIN}/impl/BluetoothService.cpp" "${MAIN}/impl/BluetoothLogic.cpp"
    "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp" "${BLUETOOTH}/ChipLogic.cpp" "${BLUETOOTH_LINK}/BluetoothLink.cpp")
target_include_directories(bluetooth_tests PRIVATE "${MAIN}/include" "${BLUETOOTH}" "${BLUETOOTH_LINK}")
target_link_libraries(bluetooth_tests PRIVATE Threads::Threads)
target_compile_options(bluetooth_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME bluetooth_tests COMMAND bluetooth_tests)
set_tests_properties(bluetooth_tests PROPERTIES TIMEOUT 120)

add_executable(audio_file_tests audio_file_tests.cpp "${MAIN}/impl/AudioFile.cpp")
target_include_directories(audio_file_tests PRIVATE fakes/audio_file "${MAIN}/include")
target_link_libraries(audio_file_tests PRIVATE Threads::Threads)
target_compile_options(audio_file_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME audio_file_tests COMMAND audio_file_tests)

add_executable(system_tests system_tests.cpp "${MAIN}/impl/SystemService.cpp" "${MAIN}/impl/ui_events.cpp"
    "${MAIN}/impl/WifiService.cpp" "${MAIN}/impl/WifiLogic.cpp" "${MAIN}/impl/WifiNetworks.cpp"
    "${MAIN}/impl/Messages.cpp" "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(system_tests PRIVATE "${MAIN}/include" fakes fakes/library)
target_link_libraries(system_tests PRIVATE Threads::Threads)
target_compile_options(system_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME system_tests COMMAND system_tests)

add_executable(wifi_tests wifi_tests.cpp "${MAIN}/impl/WifiService.cpp" "${MAIN}/impl/WifiLogic.cpp"
    "${MAIN}/impl/WifiNetworks.cpp" "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(wifi_tests PRIVATE "${MAIN}/include")
target_link_libraries(wifi_tests PRIVATE Threads::Threads)
target_compile_options(wifi_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME wifi_tests COMMAND wifi_tests)

# Setting up Wi-Fi from a phone: the requests, the name server and the service, with the real Wi-Fi service
set(SETUP_SOURCES "${MAIN}/impl/SetupApi.cpp" "${MAIN}/impl/WebRequest.cpp" "${MAIN}/impl/WifiService.cpp"
    "${MAIN}/impl/WifiLogic.cpp" "${MAIN}/impl/WifiNetworks.cpp" "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
add_executable(setup_tests setup_tests.cpp "${MAIN}/impl/SetupService.cpp" "${MAIN}/impl/DnsAnswer.cpp" ${SETUP_SOURCES})
target_include_directories(setup_tests PRIVATE "${MAIN}/include" fakes/library fakes)
target_link_libraries(setup_tests PRIVATE Threads::Threads)
target_compile_definitions(setup_tests PRIVATE SETUP_IDLE_SECONDS=8)
target_compile_options(setup_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME setup_tests COMMAND setup_tests)
set_tests_properties(setup_tests PROPERTIES TIMEOUT 120)

# The setup page in a browser on the PC, see setup_host.cpp
add_executable(setup_host setup_host.cpp ${SETUP_SOURCES})
target_include_directories(setup_host PRIVATE "${MAIN}/include" fakes/library fakes)
target_link_libraries(setup_host PRIVATE Threads::Threads)
target_compile_definitions(setup_host PRIVATE SETUP_PAGE="${MAIN}/setup/setup.html")
target_compile_options(setup_host PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4$<SEMICOLON>/utf-8,-Wall>)
if(WIN32)
    target_link_libraries(setup_host PRIVATE ws2_32)
endif()

set(RTC "${CMAKE_CURRENT_LIST_DIR}/../components/RTC_PCF85063")
add_executable(clock_tests clock_tests.cpp "${MAIN}/impl/ClockService.cpp" "${RTC}/RTC_PCF85063.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(clock_tests PRIVATE "${MAIN}/include" fakes "${RTC}")
target_link_libraries(clock_tests PRIVATE Threads::Threads)
target_compile_options(clock_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME clock_tests COMMAND clock_tests)
add_test(NAME clock_restart_tests COMMAND clock_tests restart)
add_test(NAME clock_restart_no_zone_tests COMMAND clock_tests restart_no_zone)
set_tests_properties(clock_tests clock_restart_tests clock_restart_no_zone_tests PROPERTIES TIMEOUT 120)

add_executable(radio_tests radio_tests.cpp "${MAIN}/impl/RadioService.cpp" "${MAIN}/impl/RadioLogic.cpp"
    "${MAIN}/impl/RadioStations.cpp" "${MAIN}/impl/RadioCommands.cpp" "${MAIN}/impl/Messages.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(radio_tests PRIVATE "${MAIN}/include")
target_link_libraries(radio_tests PRIVATE Threads::Threads)
target_compile_options(radio_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME radio_tests COMMAND radio_tests)
add_test(NAME radio_empty_list_tests COMMAND radio_tests empty_list)
add_test(NAME radio_broken_storage_tests COMMAND radio_tests broken_storage)

# The music player: the queue, and the service with a pretend library, sound and card
add_executable(player_tests player_tests.cpp "${MAIN}/impl/PlayerService.cpp" "${MAIN}/impl/PlayQueue.cpp"
    "${MAIN}/impl/PlayerCommands.cpp" "${MAIN}/impl/Messages.cpp" "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(player_tests PRIVATE "${MAIN}/include" fakes fakes/library)
target_link_libraries(player_tests PRIVATE Threads::Threads)
target_compile_options(player_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4$<SEMICOLON>/utf-8,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME player_tests COMMAND player_tests)
add_test(NAME player_restart_tests COMMAND player_tests restart)
add_test(NAME player_restart_paused_tests COMMAND player_tests restart_paused)
add_test(NAME player_restart_gone_tests COMMAND player_tests restart_gone)
add_test(NAME player_shutdown_mounting_tests COMMAND player_tests shutdown_mounting)
add_test(NAME player_early_shutdown_tests COMMAND player_tests early_shutdown)
set_tests_properties(player_tests player_restart_tests player_restart_paused_tests player_restart_gone_tests
    player_shutdown_mounting_tests player_early_shutdown_tests PROPERTIES TIMEOUT 300)

# What the home screen shows and asks for, with a pretend player, library, covers, radio and screen
add_executable(now_playing_tests now_playing_tests.cpp "${MAIN}/impl/NowPlaying.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(now_playing_tests PRIVATE "${MAIN}/include" fakes fakes/library)
target_link_libraries(now_playing_tests PRIVATE Threads::Threads)
target_compile_options(now_playing_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>)
add_test(NAME now_playing_tests COMMAND now_playing_tests)
set_tests_properties(now_playing_tests PROPERTIES TIMEOUT 60)

# The radio stations screen, with a pretend radio, message and screen
add_executable(station_list_tests station_list_tests.cpp "${MAIN}/impl/StationList.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(station_list_tests PRIVATE "${MAIN}/include" fakes fakes/library)
target_link_libraries(station_list_tests PRIVATE Threads::Threads)
target_compile_options(station_list_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>)
add_test(NAME station_list_tests COMMAND station_list_tests)
set_tests_properties(station_list_tests PROPERTIES TIMEOUT 60)

# The screens for Bluetooth headphones, with a pretend Bluetooth service, message and screens
add_executable(headphones_list_tests headphones_list_tests.cpp "${MAIN}/impl/HeadphonesList.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(headphones_list_tests PRIVATE "${MAIN}/include" fakes fakes/library)
target_link_libraries(headphones_list_tests PRIVATE Threads::Threads)
target_compile_options(headphones_list_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>)
add_test(NAME headphones_list_tests COMMAND headphones_list_tests)
set_tests_properties(headphones_list_tests PROPERTIES TIMEOUT 60)

# The albums of CoverFlowScreen, with a pretend library, covers and player
add_executable(cover_flow_tests cover_flow_tests.cpp "${MAIN}/impl/CoverFlow.cpp")
target_include_directories(cover_flow_tests PRIVATE "${MAIN}/include" fakes fakes/library)
target_compile_options(cover_flow_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4$<SEMICOLON>/utf-8,-Wall>)
add_test(NAME cover_flow_tests COMMAND cover_flow_tests)

# The songs of LibraryScreen, with a pretend library and player
add_executable(song_list_tests song_list_tests.cpp "${MAIN}/impl/SongList.cpp")
target_include_directories(song_list_tests PRIVATE "${MAIN}/include" fakes fakes/library)
target_compile_options(song_list_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4$<SEMICOLON>/utf-8,-Wall>)
add_test(NAME song_list_tests COMMAND song_list_tests)

# Alarms and the timer: when they ring, with pretend time and time zone, and the service, with a pretend speaker, player,
# radio, screen and storage
add_executable(alarm_tests alarm_tests.cpp "${MAIN}/impl/AlarmService.cpp" "${MAIN}/impl/AlarmLogic.cpp"
    "${MAIN}/impl/AlarmSound.cpp" "${MAIN}/impl/Messages.cpp" "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(alarm_tests PRIVATE "${MAIN}/include")
target_link_libraries(alarm_tests PRIVATE Threads::Threads)
target_compile_options(alarm_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME alarm_tests COMMAND alarm_tests)
add_test(NAME alarm_restart_tests COMMAND alarm_tests restart)
add_test(NAME alarm_restart_24_hour_tests COMMAND alarm_tests restart_24_hour)
add_test(NAME alarm_unreadable_tests COMMAND alarm_tests unreadable)
add_test(NAME alarm_sleep_tests COMMAND alarm_tests sleep)
set_tests_properties(alarm_tests alarm_restart_tests alarm_restart_24_hour_tests alarm_unreadable_tests
    alarm_sleep_tests PROPERTIES TIMEOUT 120)

# What AlarmListScreen shows and asks for, with a pretend alarm service, clock, messages and screen
add_executable(alarm_list_tests alarm_list_tests.cpp "${MAIN}/impl/AlarmList.cpp")
target_include_directories(alarm_list_tests PRIVATE "${MAIN}/include" fakes)
target_compile_options(alarm_list_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>)
add_test(NAME alarm_list_tests COMMAND alarm_list_tests)
set_tests_properties(alarm_list_tests PROPERTIES TIMEOUT 60)

# The relax session, without its screens
add_executable(relax_tests relax_tests.cpp "${MAIN}/ui/ui_relax_logic.c")
target_include_directories(relax_tests PRIVATE "${MAIN}/ui")
target_compile_options(relax_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>)
add_test(NAME relax_tests COMMAND relax_tests)
set_tests_properties(relax_tests PROPERTIES TIMEOUT 60)

# The calculations behind jumping in a file, which Audio.cpp uses
add_executable(audio_seek_tests audio_seek_tests.cpp)
target_include_directories(audio_seek_tests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../components/ESP32-audioI2S/src")
target_compile_options(audio_seek_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>)
add_test(NAME audio_seek_tests COMMAND audio_seek_tests)

add_executable(todo_tests todo_tests.cpp "${MAIN}/impl/TodoList.cpp" "${MAIN}/impl/TodoService.cpp"
    "${MAIN}/impl/Events.cpp")
target_include_directories(todo_tests PRIVATE "${MAIN}/include")
target_link_libraries(todo_tests PRIVATE Threads::Threads)
target_compile_options(todo_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME todo_tests COMMAND todo_tests)
add_test(NAME todo_off_tests COMMAND todo_tests off)
add_test(NAME todo_unreadable_tests COMMAND todo_tests unreadable)
set_tests_properties(todo_tests todo_off_tests todo_unreadable_tests PROPERTIES TIMEOUT 120)

# The messages that the device leaves, with a pretend clock, to-do list and storage
add_executable(mailbox_tests mailbox_tests.cpp "${MAIN}/impl/Mailbox.cpp" "${MAIN}/impl/MailboxService.cpp"
    "${MAIN}/impl/TodoStreak.cpp" "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(mailbox_tests PRIVATE "${MAIN}/include")
target_link_libraries(mailbox_tests PRIVATE Threads::Threads)
target_compile_options(mailbox_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME mailbox_tests COMMAND mailbox_tests)
add_test(NAME mailbox_restart_tests COMMAND mailbox_tests restart)
add_test(NAME mailbox_unreadable_tests COMMAND mailbox_tests unreadable)
set_tests_properties(mailbox_tests mailbox_restart_tests mailbox_unreadable_tests PROPERTIES TIMEOUT 120)

# When the device asks for a mood, keeping the answers, and the service with a pretend clock and storage
add_executable(mood_tests mood_tests.cpp "${MAIN}/impl/MoodLog.cpp" "${MAIN}/impl/MoodService.cpp"
    "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(mood_tests PRIVATE "${MAIN}/include")
target_link_libraries(mood_tests PRIVATE Threads::Threads)
target_compile_options(mood_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME mood_tests COMMAND mood_tests)
add_test(NAME mood_keep_tests COMMAND mood_tests keep)
add_test(NAME mood_restart_tests COMMAND mood_tests restart)
add_test(NAME mood_unreadable_tests COMMAND mood_tests unreadable)
set_tests_properties(mood_tests mood_keep_tests mood_restart_tests mood_unreadable_tests PROPERTIES TIMEOUT 120)

set(COMPONENTS "${CMAKE_CURRENT_LIST_DIR}/../components")
add_executable(touch_tests touch_tests.cpp "${COMPONENTS}/Touch_CST816/Touch_CST816.cpp")
target_include_directories(touch_tests PRIVATE fakes "${COMPONENTS}/Touch_CST816" "${COMPONENTS}/I2C_Driver")
target_compile_options(touch_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>)
add_test(NAME touch_tests COMMAND touch_tests)
set_tests_properties(touch_tests PROPERTIES TIMEOUT 60)

set_tests_properties(audio_tests audio_file_tests app_tests startup_tests battery_tests message_tests settings_tests display_tests
    ui_task_tests wifi_tests radio_tests radio_empty_list_tests radio_broken_storage_tests system_tests
    PROPERTIES TIMEOUT 300)

add_executable(timezone_tests timezone_tests.cpp "${MAIN}/impl/TimeZoneService.cpp" "${MAIN}/impl/TimeZoneData.cpp"
    "${MAIN}/impl/ui_zones.cpp" "${MAIN}/impl/ui_clock.cpp" "${MAIN}/impl/Messages.cpp" "${MAIN}/impl/Settings.cpp"
    "${MAIN}/impl/Events.cpp")
target_include_directories(timezone_tests PRIVATE "${MAIN}/include" fakes)
target_link_libraries(timezone_tests PRIVATE Threads::Threads)
target_compile_options(timezone_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME timezone_tests COMMAND timezone_tests)
add_test(NAME timezone_restart_tests COMMAND timezone_tests restart)
add_test(NAME timezone_restart_automatic_tests COMMAND timezone_tests restart_automatic)
set_tests_properties(timezone_tests timezone_restart_tests timezone_restart_automatic_tests PROPERTIES TIMEOUT 120)

# The weather, with pretend services on the internet and minutes of 10 ms
add_executable(weather_tests weather_tests.cpp "${MAIN}/impl/WeatherService.cpp" "${MAIN}/impl/WeatherLogic.cpp"
    "${MAIN}/impl/JsonRead.cpp" "${MAIN}/impl/ui_weather.cpp" "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(weather_tests PRIVATE "${MAIN}/include" fakes fakes/library)
target_link_libraries(weather_tests PRIVATE Threads::Threads)
target_compile_definitions(weather_tests PRIVATE ASK_MINUTE_MS=10)
target_compile_options(weather_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4$<SEMICOLON>/utf-8,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME weather_tests COMMAND weather_tests)
add_test(NAME weather_restart_tests COMMAND weather_tests restart)
add_test(NAME weather_no_place_tests COMMAND weather_tests no_place)
set_tests_properties(weather_tests weather_restart_tests weather_no_place_tests PROPERTIES TIMEOUT 120)

# The calendar, with a pretend server, minutes of 10 ms and the made-up files in calendar_samples/
add_executable(calendar_tests calendar_tests.cpp "${MAIN}/impl/CalendarReader.cpp" "${MAIN}/impl/CalendarLogic.cpp"
    "${MAIN}/impl/CalendarService.cpp" "${MAIN}/impl/ui_calendar.cpp" "${MAIN}/impl/TimeZoneService.cpp"
    "${MAIN}/impl/TimeZoneData.cpp" "${MAIN}/impl/Settings.cpp" "${MAIN}/impl/Events.cpp")
target_include_directories(calendar_tests PRIVATE "${MAIN}/include" fakes fakes/library)
target_link_libraries(calendar_tests PRIVATE Threads::Threads)
target_compile_definitions(calendar_tests PRIVATE ASK_MINUTE_MS=10 CALENDAR_SAMPLES="${CMAKE_CURRENT_LIST_DIR}/calendar_samples")
target_compile_options(calendar_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4$<SEMICOLON>/utf-8,-Wall>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
add_test(NAME calendar_tests COMMAND calendar_tests)
add_test(NAME calendar_reading_tests COMMAND calendar_tests reading)
add_test(NAME calendar_restart_tests COMMAND calendar_tests restart)
set_tests_properties(calendar_tests calendar_reading_tests calendar_restart_tests PROPERTIES TIMEOUT 180)

# A shutdown can come at the start of the device, before the services that use the SD card. Each in a process of its own,
# because leaving the card is for good
foreach(users audio_file upload library cover)
    add_test(NAME ${users}_early_shutdown_tests COMMAND ${users}_tests early_shutdown)
    set_tests_properties(${users}_early_shutdown_tests PROPERTIES TIMEOUT 60)
endforeach()

# Firmware with features left out, see docs/configuration.md. Each list of options has its own sdkconfig.h
function(add_left_out_tests name options)
    add_executable(${name} ${ARGN})
    mika_config_header("${CMAKE_CURRENT_BINARY_DIR}/${name}_config" "${CMAKE_CURRENT_LIST_DIR}/${options}")
    target_include_directories(${name} BEFORE PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/${name}_config")
    target_include_directories(${name} PRIVATE "${MAIN}/include" fakes fakes/library)
    target_link_libraries(${name} PRIVATE Threads::Threads)
    target_compile_options(${name} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4$<SEMICOLON>/utf-8,-Wall>
        $<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>${CMAKE_CURRENT_LIST_DIR}/refusing_mutex.h)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 300)
endfunction()

add_left_out_tests(left_out_tests left_out/no_music_no_todo left_out_tests.cpp "${MAIN}/impl/UploadApi.cpp" "${MAIN}/impl/WebRequest.cpp"
    "${MAIN}/impl/RadioStations.cpp" "${MAIN}/impl/CalendarLogic.cpp" "${MAIN}/impl/Mailbox.cpp"
    "${MAIN}/impl/TodoStreak.cpp" "${MAIN}/impl/NowPlaying.cpp" "${MAIN}/impl/Events.cpp" fakes/radio_list.cpp fakes/calendar.cpp)
add_left_out_tests(radio_only_tests left_out/no_music_no_todo radio_tests.cpp "${MAIN}/impl/RadioService.cpp"
    "${MAIN}/impl/RadioLogic.cpp" "${MAIN}/impl/RadioStations.cpp" "${MAIN}/impl/RadioCommands.cpp"
    "${MAIN}/impl/Messages.cpp" "${MAIN}/impl/Events.cpp")
add_left_out_tests(alarm_only_tests left_out/only_alarms alarm_only_tests.cpp "${MAIN}/impl/AlarmService.cpp"
    "${MAIN}/impl/AlarmLogic.cpp" "${MAIN}/impl/AlarmSound.cpp" "${MAIN}/impl/Messages.cpp" "${MAIN}/impl/Settings.cpp"
    "${MAIN}/impl/Events.cpp")
