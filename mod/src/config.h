#pragma once
#include <string>

namespace shmp {

struct Config {
    std::string host = SHMP_RELAY_HOST; // baked in from relay.host, 127.0.0.1 without one
    int port = 27015;
    std::string room = "default";
    std::string name = "player";
    bool sendLog = true; // send this mod's own log to the relay
    std::string key = SHMP_JOIN_KEY; // baked in at build time from join.key
};

// reads [net] from the ini, then applies env overrides:
// SHMP_SERVER (host or host:port), SHMP_ROOM, SHMP_NAME, SHMP_JOIN_KEY
Config loadConfig(const std::wstring& iniPath);

} // namespace shmp
