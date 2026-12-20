// Copyright (C) 2026 Are "Thunder" Kristiansen
#pragma once
#include <cstdint>
#ifdef _WIN32
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#endif

namespace ses {
class LocalPort final {
#ifdef _WIN32
    using Handle = SOCKET;
    static constexpr Handle invalid = INVALID_SOCKET;
#else
    using Handle = int;
    static constexpr Handle invalid = -1;
#endif
    Handle fd = invalid;
    std::uint16_t local = 0, target = 0;
    static sockaddr_in loop(std::uint16_t port) {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = htons(port);
        return a;
    }
public:
    LocalPort() = default;
    LocalPort(const LocalPort&) = delete;
    LocalPort& operator=(const LocalPort&) = delete;
    ~LocalPort() {
        if (fd == invalid) return;
#ifdef _WIN32
        closesocket(fd);
#else
        close(fd);
#endif
    }
    bool open(std::uint16_t destination) {
        if (fd != invalid) return false;
        fd = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (fd == invalid) return false;
        auto a = loop(0);
#ifdef _WIN32
        u_long on = 1;
        if (ioctlsocket(fd, FIONBIO, &on)) return false;
        int len = sizeof(a);
#else
        if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0) return false;
        socklen_t len = sizeof(a);
#endif
        if (::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) ||
            getsockname(fd, reinterpret_cast<sockaddr*>(&a), &len)) return false;
        local = ntohs(a.sin_port);
        target = destination;
        return local && local != target;
    }
    std::uint16_t port() const { return local; }
    void setTarget(std::uint16_t port) { target = port; }
    bool deliver(const void* data, int size) {
        if (!target || target == local || !data || size <= 0 || size > 65507) return false;
        const auto to = loop(target);
        return sendto(fd, static_cast<const char*>(data), size, 0,
            reinterpret_cast<const sockaddr*>(&to), sizeof(to)) == size;
    }
    int read(char* data, int capacity) {
        sockaddr_in from{};
#ifdef _WIN32
        int len = sizeof(from);
#else
        socklen_t len = sizeof(from);
#endif
        const int n = static_cast<int>(recvfrom(fd, data, capacity, 0,
            reinterpret_cast<sockaddr*>(&from), &len));
        if (n <= 0 || from.sin_addr.s_addr != htonl(INADDR_LOOPBACK)) return 0;
        const auto source = ntohs(from.sin_port);
        if (!source || source == local || (target && target != source)) return 0;
        target = source;
        return n;
    }
};
}
