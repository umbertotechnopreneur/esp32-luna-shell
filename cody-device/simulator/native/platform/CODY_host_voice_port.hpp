#pragma once
#include "esp_err.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cerrno>

// This port is only linked into Studio. Python owns the isolated authenticated loopback sockets.
namespace voice_port {
using Crypto = int (*)(uint32_t, const uint8_t *, const uint8_t *, const uint8_t *, size_t, size_t, uint8_t *, size_t);
using Datagram = int (*)(uint32_t, uint8_t *, size_t);
extern std::atomic<bool> enabled;
extern Crypto crypto;
extern Datagram datagram;

// No parameters. A bound synthetic peer is required before a capture can start.
inline bool open() { return enabled.load(std::memory_order_acquire); }
// ip: Address supplied by the isolated transport driver.
inline bool matches(const char *ip) { return open() && std::strcmp(ip, "127.0.0.1") == 0; }
// ip: Audio may only go to the explicitly configured loopback peer.
inline bool select_peer(const char *ip) { return matches(ip); }

// result: Python socket return count, -2 for would-block, -1 for I/O failure.
inline int socket_result(int result)
{
    if (result >= 0) return result;
    errno = result == -2 ? EAGAIN : EIO;
    return -1;
}
// data: Sealed datagram, borrowed read-only by the send callback.
// size: Datagram byte count.
inline int send(const uint8_t *data, size_t size)
{
    return socket_result(datagram(0, const_cast<uint8_t *>(data), size));
}
// data: Receives one datagram from the connected loopback socket.
// size: Writable bytes.
// from_peer: The kernel's connected UDP socket filters the source.
inline int receive(uint8_t *data, size_t size, bool &from_peer)
{
    const int count = socket_result(datagram(1, data, size));
    from_peer = count >= 0;
    return count;
}
// key: Synthetic pairing key.
// data: Exact firmware session derivation message.
// size: Message bytes.
// out: Receives the 32-byte HMAC.
inline esp_err_t key_for(const uint8_t *key, const uint8_t *data, size_t size, uint8_t *out)
{
    return crypto(0, key, nullptr, data, 0, size, out, 32) == 32 ? ESP_OK : ESP_FAIL;
}
// encrypt: Selects sealing or opening.
// key: Current session key.
// nonce: Domain and wire packet sequence.
// packet: Authenticated header followed by source bytes.
// header: Header bytes.
// size: Source bytes including a tag when opening.
// out: Output buffer.
// capacity: Writable bytes.
// produced: Receives actual output length after authentication.
inline esp_err_t aead(bool encrypt, const uint8_t *key, const uint8_t *nonce, const uint8_t *packet,
    size_t header, size_t size, uint8_t *out, size_t capacity, size_t &produced)
{
    const int count = crypto(encrypt ? 1 : 2, key, nonce, packet, header, size, out, capacity);
    if (count < 0 || static_cast<size_t>(count) > capacity) return ESP_FAIL;
    produced = static_cast<size_t>(count);
    return ESP_OK;
}
}

// out: Synthetic recording ID. Each simulator connection has a new random key and nonce.
// size: Length expected by the firmware owner.
inline void esp_fill_random(void *out, size_t size)
{
    static std::atomic<uint64_t> next{1};
    const uint64_t id = next.fetch_add(1);
    std::memset(out, 0, size);
    std::memcpy(out, &id, size < sizeof(id) ? size : sizeof(id));
}
