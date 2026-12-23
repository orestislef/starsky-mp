cmake_minimum_required(VERSION 3.20)
project(starsky_mp CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "build this 32-bit (vcvarsall x86). StarskyPC.exe is a 32-bit process.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# static crt so the asi does not need a vc redist next to the game
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options(/W4 /utf-8)
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)

# the relay's join key is compiled into the mod. build.bat creates the file.
set(KEY_FILE "${CMAKE_SOURCE_DIR}/../join.key")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${KEY_FILE}")
file(STRINGS "${KEY_FILE}" JOIN_KEY LIMIT_COUNT 1)
string(LENGTH "${JOIN_KEY}" JOIN_KEY_LEN)
if(NOT JOIN_KEY_LEN EQUAL 32 OR NOT JOIN_KEY MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "join.key must be 32 hex characters")
endif()

# optional: a relay.host file sets the server the mod connects to out of the box
set(HOST_FILE "${CMAKE_SOURCE_DIR}/../relay.host")
set(RELAY_HOST "127.0.0.1")
if(EXISTS "${HOST_FILE}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${HOST_FILE}")
    file(STRINGS "${HOST_FILE}" RELAY_HOST LIMIT_COUNT 1)
endif()

set(MOD_SOURCES
    src/dllmain.cpp
    src/config.cpp
    src/log.cpp
    src/net.cpp
    src/session.cpp
    src/game_sim.cpp
    src/game_starsky.cpp
)
add_library(starsky_mp SHARED ${MOD_SOURCES})
# the test build: the same mod, plus a read only search for the cars in the game's memory, and it
# gets newer test builds by itself, signed with the key that belongs to dev_update.pub
file(STRINGS dev_update.pub UPDATE_KEY LIMIT_COUNT 1)
file(STRINGS dev_build.txt DEV_BUILD LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS dev_update.pub dev_build.txt)
add_library(starsky_mp_probe SHARED ${MOD_SOURCES} src/probe.cpp src/update.cpp)
target_compile_definitions(starsky_mp_probe PRIVATE SHMP_PROBE
    SHMP_DEV_BUILD=${DEV_BUILD} "SHMP_UPDATE_KEY=\"${UPDATE_KEY}\"")
target_link_libraries(starsky_mp_probe PRIVATE winmm winhttp bcrypt shell32)
foreach(mod starsky_mp starsky_mp_probe)
    set_target_properties(${mod} PROPERTIES PREFIX "" SUFFIX ".asi")
    target_link_libraries(${mod} PRIVATE ws2_32)
    target_compile_definitions(${mod} PRIVATE
        "SHMP_JOIN_KEY=\"${JOIN_KEY}\""
        "SHMP_RELAY_HOST=\"${RELAY_HOST}\"")
endforeach()

add_executable(shmp_host test/host.cpp)

add_subdirectory(../installer installer)
