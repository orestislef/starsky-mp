# starsky-mp-setup.exe: one file that holds the mod and the asi loader and puts them in the game folder.
# the loader is pinned to one release and checked by hash.
set(SETUP_VERSION 0.1.3) # same as the release
string(REPLACE "." "," SETUP_VERSION_COMMAS ${SETUP_VERSION})

set(LOADER_ZIP "${CMAKE_BINARY_DIR}/loader-10.1.4.zip")
set(LOADER_DIR "${CMAKE_BINARY_DIR}/loader-10.1.4")
set(LOADER_FILE "${LOADER_DIR}/dinput8.dll")
if(NOT EXISTS "${LOADER_FILE}")
    file(DOWNLOAD
        https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/download/v10.1.4/Ultimate-ASI-Loader-NoPDB.zip
        "${LOADER_ZIP}"
        EXPECTED_HASH SHA256=3b4b3a491ae0a55cb9c2a4ad0106dc4126368a7efb2e02d39d4f7119fd129a0a)
    file(ARCHIVE_EXTRACT INPUT "${LOADER_ZIP}" DESTINATION "${LOADER_DIR}" PATTERNS dinput8.dll)
endif()

set(ASI_FILE "${CMAKE_BINARY_DIR}/starsky_mp.asi")
enable_language(RC)
configure_file(setup.rc.in setup.rc @ONLY)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/setup.rc" PROPERTIES
    OBJECT_DEPENDS "${ASI_FILE};${LOADER_FILE};${CMAKE_CURRENT_SOURCE_DIR}/licenses.txt")

# the session code is the mod's own, the setup only uses it to send its log
set(MOD_SRC "${CMAKE_SOURCE_DIR}/src")
add_executable(starsky-mp-setup WIN32 setup.cpp setup.manifest "${CMAKE_CURRENT_BINARY_DIR}/setup.rc"
    ${MOD_SRC}/config.cpp ${MOD_SRC}/log.cpp ${MOD_SRC}/net.cpp ${MOD_SRC}/session.cpp)
target_include_directories(starsky-mp-setup PRIVATE ${MOD_SRC})
add_dependencies(starsky-mp-setup starsky_mp)
target_compile_definitions(starsky-mp-setup PRIVATE UNICODE _UNICODE
    "SHMP_JOIN_KEY=\"${JOIN_KEY}\""
    "SHMP_RELAY_HOST=\"${RELAY_HOST}\""
    "SETUP_VERSION=\"${SETUP_VERSION}\"")
target_link_libraries(starsky-mp-setup PRIVATE comctl32 shell32 ole32 advapi32 user32 ws2_32)
set_target_properties(starsky-mp-setup PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
