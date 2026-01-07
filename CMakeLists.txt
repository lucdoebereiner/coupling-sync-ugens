cmake_minimum_required(VERSION 3.12)

project(CouplingSyncUGens
    VERSION 1.0.0
    DESCRIPTION "Harmonic Coupling and Synchronization UGens for SuperCollider"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Options
option(SUPERNOVA "Build plugins for supernova" OFF)
option(SC_PATH "Path to SuperCollider source" "")

# Find SuperCollider source
if(SC_PATH)
    set(SC_SOURCE_DIR ${SC_PATH})
elseif(DEFINED ENV{SC_PATH})
    set(SC_SOURCE_DIR $ENV{SC_PATH})
else()
    if(EXISTS "${CMAKE_SOURCE_DIR}/../supercollider")
        set(SC_SOURCE_DIR "${CMAKE_SOURCE_DIR}/../supercollider")
    elseif(EXISTS "${CMAKE_SOURCE_DIR}/supercollider")
        set(SC_SOURCE_DIR "${CMAKE_SOURCE_DIR}/supercollider")
    elseif(EXISTS "$ENV{HOME}/supercollider")
        set(SC_SOURCE_DIR "$ENV{HOME}/supercollider")
    elseif(EXISTS "$ENV{HOME}/src/supercollider")
        set(SC_SOURCE_DIR "$ENV{HOME}/src/supercollider")
    else()
        message(FATAL_ERROR
            "SuperCollider source not found. Set SC_PATH:\n"
            "  cmake -DSC_PATH=/path/to/supercollider ..")
    endif()
endif()

message(STATUS "SuperCollider source: ${SC_SOURCE_DIR}")

if(NOT EXISTS "${SC_SOURCE_DIR}/include/plugin_interface/SC_PlugIn.h")
    message(FATAL_ERROR "SC_PlugIn.h not found in ${SC_SOURCE_DIR}/include/plugin_interface")
endif()

# Include directories
include_directories(
    ${SC_SOURCE_DIR}/include/plugin_interface
    ${SC_SOURCE_DIR}/include/common
    ${SC_SOURCE_DIR}/common
)

# Platform settings
if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")
    set(CMAKE_OSX_ARCHITECTURES "x86_64;arm64" CACHE STRING "Build architectures")
    set(PLUGIN_EXTENSION ".scx")
    add_compile_definitions(SC_DARWIN)
    set(INSTALL_PATH "$ENV{HOME}/Library/Application Support/SuperCollider/Extensions/CouplingSyncUGens")
elseif(WIN32)
    set(PLUGIN_EXTENSION ".scx")
    add_compile_definitions(SC_WIN32)
    set(INSTALL_PATH "$ENV{LOCALAPPDATA}/SuperCollider/Extensions/CouplingSyncUGens")
else()
    set(PLUGIN_EXTENSION ".so")
    add_compile_definitions(SC_LINUX)
    add_compile_options(-fPIC)
    set(INSTALL_PATH "$ENV{HOME}/.local/share/SuperCollider/Extensions/CouplingSyncUGens")
endif()

# Compiler flags
add_compile_options(-O3 -ffast-math)
if(NOT APPLE)
    add_compile_options(-march=native)
endif()

# --- HarmWarp ---
add_library(HarmWarp MODULE plugins/HarmWarp/HarmWarp.cpp)
set_target_properties(HarmWarp PROPERTIES PREFIX "" SUFFIX ${PLUGIN_EXTENSION})

# --- Coupling ---
add_library(Coupling MODULE plugins/Coupling/Coupling.cpp)
set_target_properties(Coupling PROPERTIES PREFIX "" SUFFIX ${PLUGIN_EXTENSION})

# --- SyncGates ---
add_library(SyncGates MODULE plugins/SyncGates/SyncGates.cpp)
set_target_properties(SyncGates PROPERTIES PREFIX "" SUFFIX ${PLUGIN_EXTENSION})

# Supernova builds (optional)
if(SUPERNOVA)
    add_library(HarmWarp_supernova MODULE plugins/HarmWarp/HarmWarp.cpp)
    target_compile_definitions(HarmWarp_supernova PRIVATE SUPERNOVA)
    set_target_properties(HarmWarp_supernova PROPERTIES PREFIX "" SUFFIX ${PLUGIN_EXTENSION})

    add_library(Coupling_supernova MODULE plugins/Coupling/Coupling.cpp)
    target_compile_definitions(Coupling_supernova PRIVATE SUPERNOVA)
    set_target_properties(Coupling_supernova PROPERTIES PREFIX "" SUFFIX ${PLUGIN_EXTENSION})

    add_library(SyncGates_supernova MODULE plugins/SyncGates/SyncGates.cpp)
    target_compile_definitions(SyncGates_supernova PRIVATE SUPERNOVA)
    set_target_properties(SyncGates_supernova PROPERTIES PREFIX "" SUFFIX ${PLUGIN_EXTENSION})
endif()

# Install
install(TARGETS HarmWarp Coupling SyncGates LIBRARY DESTINATION ${INSTALL_PATH})
install(FILES 
    plugins/HarmWarp/HarmWarp.sc 
    plugins/Coupling/Coupling.sc 
    plugins/SyncGates/SyncGates.sc
    DESTINATION ${INSTALL_PATH}/Classes)
install(FILES 
    plugins/HarmWarp/HarmWarp.schelp 
    plugins/Coupling/Coupling.schelp 
    plugins/SyncGates/SyncGates.schelp
    DESTINATION ${INSTALL_PATH}/HelpSource/Classes)

if(SUPERNOVA)
    install(TARGETS HarmWarp_supernova Coupling_supernova SyncGates_supernova 
            LIBRARY DESTINATION ${INSTALL_PATH})
endif()

# Summary
message(STATUS "")
message(STATUS "CouplingSyncUGens configuration:")
message(STATUS "  Platform: ${CMAKE_SYSTEM_NAME}")
message(STATUS "  Supernova: ${SUPERNOVA}")
message(STATUS "  Install path: ${INSTALL_PATH}")
message(STATUS "")
message(STATUS "Build:")
message(STATUS "  mkdir build && cd build")
message(STATUS "  cmake -DSC_PATH=/path/to/supercollider ..")
message(STATUS "  make && make install")
message(STATUS "")
