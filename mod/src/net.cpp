#include "net.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include "log.h"

namespace shmp {

bool NetClient::open(const std::string& host, int port) {
    close();
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        logf("net: WSAStartup failed");
        return false;
    }
    wsa_ = true;

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_protocol = IPPROTO_UDP;
    addrinfo* res = nullptr;
    std::string portStr = std::to_string(port);
    if (getaddrinfo(host.c_str(), portStr.c_str(), &hints, &res) != 0 || !res) {
        logf("net: cannot resolve %s", host.c_str());
        close();
        return false;
    }

    SOCKET s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    bool ok = s != INVALID_SOCKET && connect(s, res->ai_addr, static_cast<int>(res->ai_addrlen)) == 0;
    freeaddrinfo(res);
    u_long nonBlocking = 1;
    if (ok) ok = ioctlsocket(s, FIONBIO, &nonBlocking) == 0;
    if (!ok) {
        logf("net: socket setup failed, wsa error %d", WSAGetLastError());
        if (s != INVALID_SOCKET) closesocket(s);
        close();
        return false;
    }
    sock_ = s;
    return true;
}

void NetClient::close() {
    if (sock_ != INVALID_SOCKET) {
        closesocket(static_cast<SOCKET>(sock_));
        sock_ = INVALID_SOCKET;
    }
    if (wsa_) {
        WSACleanup();
        wsa_ = false;
    }
}

void NetClient::send(const void* data, int len) {
    if (sock_ == INVALID_SOCKET) return;
    ::send(static_cast<SOCKET>(sock_), static_cast<const char*>(data), len, 0);
}

int NetClient::recv(void* buf, int cap) {
    if (sock_ == INVALID_SOCKET) return 0;
    // a connected udp socket reports WSAECONNRESET when the server port is closed.
    // that is the same as silence for us, the session handles the timeout.
    int n = ::recv(static_cast<SOCKET>(sock_), static_cast<char*>(buf), cap, 0);
    return n > 0 ? n : 0;
}

} // namespace shmp
