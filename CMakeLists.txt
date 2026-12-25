# NCAA Football 2004 (original Xbox, USA), statically recompiled

cmake_minimum_required(VERSION 3.25)
project(NCAA2004 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# the SDK: the sdk/ submodule, a checkout beside this repository, else downloaded
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sdk/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/sdk)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBERecomp/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBERecomp)
else()
    include(FetchContent)
    FetchContent_Declare(xbe_sdk GIT_REPOSITORY https://github.com/digitalpigskin/XboxXBERecomp.git GIT_TAG college-football-2004)
    FetchContent_MakeAvailable(xbe_sdk)
    set(SDK ${xbe_sdk_SOURCE_DIR})
endif()
# custom rosters (docs/rosters.md): the ncaa_roster tool and its tests. Host tools with no game data, so they
# build in the host-tools configuration too; the game itself compiles src/roster through XBE_HOST_SOURCES.
add_library(ncaa_roster_core STATIC src/roster/roster.cpp src/roster/unpack.cpp ${SDK}/runtime/kernel/disc.cpp ${SDK}/runtime/kernel/crypto.cpp)
target_include_directories(ncaa_roster_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${SDK}/runtime)
target_compile_definitions(ncaa_roster_core PUBLIC _CRT_SECURE_NO_WARNINGS)
add_executable(ncaa_roster tools/ncaa_roster.cpp)
target_link_libraries(ncaa_roster PRIVATE ncaa_roster_core)
add_executable(test_roster tools/test_roster.cpp)
target_link_libraries(test_roster PRIVATE ncaa_roster_core)
# the last game's advice in the launcher: the SDK's rules alone (runtime/app/last_game.h)
add_executable(test_last_game tools/test_last_game.cpp)
target_include_directories(test_last_game PRIVATE ${SDK}/runtime)
# the launcher's controller setup: which input answers each request (runtime/core/pad_capture.h)
add_executable(test_pad_capture tools/test_pad_capture.cpp)
target_include_directories(test_pad_capture PRIVATE ${SDK}/runtime)

option(XBE_HOST_TOOLS_ONLY "build only the SDK's host tools, not the game" OFF)
if(XBE_HOST_TOOLS_ONLY)
    include(${SDK}/cmake/XbeTools.cmake)
    return()
endif()
include(${SDK}/cmake/XbeRecomp.cmake)

file(GLOB XBE_HOST_SOURCES CONFIGURE_DEPENDS src/*/*.cpp)
list(FILTER XBE_HOST_SOURCES EXCLUDE REGEX "/src/game/")

# partitions as xbe_symbols wrote them into config/game.toml
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS config/game.toml)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/config/game.toml)
    file(STRINGS config/game.toml GAME_PARTITIONS REGEX "^partitions *=")
    string(REGEX MATCH "[0-9]+" GAME_PARTITIONS "${GAME_PARTITIONS}")
endif()
if(NOT GAME_PARTITIONS)
    set(GAME_PARTITIONS 8)
endif()

add_xbe_image(NCAA2004 default.xbe game.toml ${GAME_PARTITIONS} game)
