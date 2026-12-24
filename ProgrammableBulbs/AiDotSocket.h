#pragma once
#include <stdint.h>

// Nonblocking transport. IPv4 addresses stay in network byte order.
namespace aidot::io {
int broadcast(int &fd, const uint8_t *packet, int size);
int datagram(int fd, uint8_t *packet, int size, uint32_t &ip);
uint32_t address(const char *ip);
int dial(uint32_t ip);
int connected(int fd); // 1 ready, 0 connecting, -1 failed
int readSome(int fd, uint8_t *dst, int capacity); // 0 would block, -1 closed
bool writeFrame(int fd, const uint8_t *data, int size);
void release(int &fd);
}  // namespace aidot::io
