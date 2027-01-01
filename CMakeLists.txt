cmake_minimum_required(VERSION 3.21)
project(InkDesk LANGUAGES CXX OBJCXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OBJCXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Pdf)
find_package(ZLIB REQUIRED)
qt_standard_project_setup()

# Everything except main(), so the tests can use it too.
add_library(inkcore STATIC
    src/io/zip.cpp
    src/model/action.cpp
    src/platform/mac/float_window.mm
    src/ui/editing.cpp
    src/ui/overlay.cpp
    src/ui/sessions.cpp
)
target_compile_options(inkcore PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(inkcore PUBLIC Qt6::Widgets Qt6::Pdf ZLIB::ZLIB "-framework Cocoa")
set_source_files_properties(src/platform/mac/float_window.mm
    PROPERTIES COMPILE_OPTIONS -fobjc-arc)

qt_add_executable(inkdesk
    src/app/hotkeys.cpp
    src/app/main.cpp
)
target_compile_options(inkdesk PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(inkdesk PRIVATE inkcore "-framework Carbon")

enable_testing()
add_executable(inkdesk_test tests/test_main.cpp src/app/hotkeys.cpp)
target_link_libraries(inkdesk_test PRIVATE inkcore "-framework Carbon")
add_test(NAME inkdesk COMMAND inkdesk_test)
set_tests_properties(inkdesk PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
