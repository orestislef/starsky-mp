#pragma once
#include <cstdint>
#include <string>

namespace shmp {

// non blocking udp socket bound to one server address
class NetClient {
public:
    ~NetClient() { close(); }
    bool open(const std::string& host, int port);
    void close();
    void send(const void* data, int len);
    // returns bytes read, 0 when nothing is waiting
    int recv(void* buf, int cap);

private:
    uintptr_t sock_ = ~static_cast<uintptr_t>(0);
    bool wsa_ = false;
};

} // namespace shmp
