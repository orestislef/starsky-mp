# starsky-mp-setup.exe: one file that holds the mod and the asi loader and puts them in the game folder.
# the loader is pinned to one release and checked by hash.
set(SETUP_VERSION 0.1.4) # same as the release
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

enable_language(RC)
# the session code is the mod's own, the setup only uses it to send its log
set(MOD_SRC "${CMAKE_SOURCE_DIR}/src")

function(add_setup name mod)
    set(ASI_FILE "${CMAKE_BINARY_DIR}/${mod}.asi")
    set(RC_FILE "${CMAKE_CURRENT_BINARY_DIR}/${name}.rc")
    configure_file(setup.rc.in "${RC_FILE}" @ONLY)
    set_source_files_properties("${RC_FILE}" PROPERTIES
        OBJECT_DEPENDS "${ASI_FILE};${LOADER_FILE};${CMAKE_CURRENT_SOURCE_DIR}/licenses.txt")
    add_executable(${name} WIN32 setup.cpp setup.manifest "${RC_FILE}"
        ${MOD_SRC}/config.cpp ${MOD_SRC}/log.cpp ${MOD_SRC}/net.cpp ${MOD_SRC}/session.cpp)
    target_include_directories(${name} PRIVATE ${MOD_SRC})
    add_dependencies(${name} ${mod})
    target_compile_definitions(${name} PRIVATE UNICODE _UNICODE
        "SHMP_JOIN_KEY=\"${JOIN_KEY}\""
        "SHMP_RELAY_HOST=\"${RELAY_HOST}\""
        "SETUP_VERSION=\"${SETUP_VERSION}\"")
    target_link_libraries(${name} PRIVATE comctl32 shell32 ole32 advapi32 user32 ws2_32)
    set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endfunction()

add_setup(starsky-mp-setup starsky_mp)
add_setup(starsky-mp-probe-setup starsky_mp_probe)
target_compile_definitions(starsky-mp-probe-setup PRIVATE SHMP_PROBE)
