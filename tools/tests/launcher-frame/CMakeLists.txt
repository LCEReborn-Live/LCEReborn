cmake_minimum_required(VERSION 3.21)
project(LauncherFrameChecks LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Widgets Test)
add_executable(frame-test ../launcher_frame_test.cpp
    ../../../launcher/LauncherFrame.cpp ../../../launcher/Widgets.cpp
    ../../../launcher/GameArt.cpp ../../../launcher/LauncherPaths.cpp)
target_include_directories(frame-test PRIVATE ../../../launcher)
target_link_libraries(frame-test PRIVATE Qt6::Widgets Qt6::Test)
enable_testing()
add_test(NAME window-controls COMMAND frame-test)
