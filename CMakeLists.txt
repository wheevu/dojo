cmake_minimum_required(VERSION 3.16)

project(NeetCodeReviewer VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network)

qt_standard_project_setup()

qt_add_executable(NeetCodeReviewer
    resources/app.qrc
    src/app_paths.cpp
    src/app_paths.h
    src/main.cpp
    src/main_window.cpp
    src/main_window.h
    src/metadata_catalog.cpp
    src/metadata_catalog.h
    src/models.cpp
    src/models.h
    src/repo_scanner.cpp
    src/repo_scanner.h
    src/session_store.cpp
    src/session_store.h
    src/test_generator.cpp
    src/test_generator.h
    src/web_app_server.cpp
    src/web_app_server.h
    src/web_bridge.cpp
    src/web_bridge.h
    src/assistant_host.cpp
    src/assistant_host.h
    src/bank_queue.cpp
    src/bank_queue.h
    src/attempt_log.cpp
    src/attempt_log.h
    src/exercise_bank.cpp
    src/exercise_bank.h
    src/progress.cpp
    src/progress.h
)

target_link_libraries(NeetCodeReviewer PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network)

set_target_properties(NeetCodeReviewer PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/judge/CMakeLists.txt")
    add_subdirectory(judge)
endif()
