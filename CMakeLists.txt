cmake_minimum_required(VERSION 3.28)

project(
    VirtualAudioDevice
    VERSION 0.1.0
    DESCRIPTION "Virtual headphones, audio passthrough, and lossless recording for Windows 11"
    LANGUAGES CXX
)

if(NOT WIN32)
    message(FATAL_ERROR "Virtual Audio Device targets Windows only.")
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(VadCompilerOptions)

option(VAD_BUILD_APP "Build the Qt desktop application" ON)
option(VAD_BUILD_SERVICE "Build the privileged Windows service" ON)
option(VAD_BUILD_TESTS "Build user-mode tests" ON)

message(STATUS "Virtual Audio Device project scaffold")
message(STATUS "User-mode targets will be enabled as their source files are introduced.")
message(STATUS "The WDK driver is built by its dedicated Visual Studio project.")
