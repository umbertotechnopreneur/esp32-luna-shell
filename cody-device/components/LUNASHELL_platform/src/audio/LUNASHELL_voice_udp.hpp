#pragma once
#include "esp_log.h"
#include "lwip/sockets.h"
#include "lwip/inet.h"
#include <fcntl.h>
#include <cerrno>
#include <unistd.h>

namespace voice_port {
inline constexpr char kTag[] = "Cody_voice_udp";
inline int s_socket = -1;
inline sockaddr_in s_peer{};

// No parameters. Called by the serialized transport owner.
// Exception: Logs the socket error and closes an incompletely configured descriptor.
inline bool open()
{
    if (s_socket < 0) {
        s_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s_socket < 0) {
            ESP_LOGE(kTag, "Audio socket creation failed: errno=%d", errno);
            return false;
        }
        const int flags = fcntl(s_socket, F_GETFL, 0);
        if (flags < 0 || fcntl(s_socket, F_SETFL, flags | O_NONBLOCK) < 0) {
            ESP_LOGE(kTag, "Audio socket flags failed: errno=%d", errno);
            if (close(s_socket) != 0) {
                ESP_LOGE(kTag, "Audio socket cleanup failed: errno=%d", errno);
            }
            s_socket = -1;
            return false;
        }
    }
    return true;
}

// ip: IPv4 address from the authenticated paired link.
inline bool select_peer(const char *ip)
{
    s_peer = {};
    s_peer.sin_family = AF_INET;
    s_peer.sin_port = htons(42119);
    return inet_pton(AF_INET, ip, &s_peer.sin_addr) == 1;
}

// ip: Current authenticated link address.
inline bool matches(const char *ip)
{
    in_addr address{};
    return inet_pton(AF_INET, ip, &address) == 1 && address.s_addr == s_peer.sin_addr.s_addr;
}

// data: Complete authenticated datagram.
// size: Wire size including the tag.
// Exception: Preserves sendto's return value and errno.
inline int send(const uint8_t *data, size_t size)
{
    return sendto(s_socket, data, size, 0, reinterpret_cast<const sockaddr *>(&s_peer), sizeof(s_peer));
}

// data: Output buffer for a single datagram.
// capacity: Writable buffer size.
// from_peer: True only for a response from the retained address and port.
// Exception: Preserves recvfrom's return value and errno.
inline int receive(uint8_t *data, size_t capacity, bool &from_peer)
{
    sockaddr_in source{};
    socklen_t size = sizeof(source);
    const int count = recvfrom(s_socket, data, capacity, MSG_DONTWAIT, reinterpret_cast<sockaddr *>(&source), &size);
    from_peer = count >= 0 && source.sin_addr.s_addr == s_peer.sin_addr.s_addr && source.sin_port == s_peer.sin_port;
    return count;
}
}
