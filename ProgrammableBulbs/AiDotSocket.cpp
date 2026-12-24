#include "AiDotSocket.h"
#include <WiFi.h>
#include <lwip/sockets.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>

namespace aidot::io {
void release(int &fd) {
  if (fd>=0) close(fd);
  fd = -1;
}
static int openSocket(int type) {
  int fd = socket(AF_INET,type,0);
  if (fd>=0 && fcntl(fd,F_SETFL,O_NONBLOCK)<0) release(fd);
  return fd;
}
static sockaddr_in endpoint(uint32_t ip, int port) {
  sockaddr_in addr = {};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  addr.sin_addr.s_addr = ip;
  return addr;
}
static bool local(uint32_t ip) {
  uint32_t self = WiFi.localIP(), mask = WiFi.subnetMask();
  return ip && ip!=self && mask && (ip & mask)==(self & mask) &&
         (ip | mask)!=UINT32_MAX && (ip & ~mask)!=0;
}
uint32_t address(const char *ip) {
  in_addr addr;
  return inet_pton(AF_INET,ip,&addr)==1 && local(addr.s_addr) ? addr.s_addr : 0;
}
int broadcast(int &fd, const uint8_t *packet, int size) {
  if (fd<0) {
    fd = openSocket(SOCK_DGRAM);
    int enable = 1;
    if (fd<0 || setsockopt(fd,SOL_SOCKET,SO_BROADCAST,&enable,sizeof(enable))<0) {
      release(fd);
      return -1;
    }
  }
  auto dst = endpoint(INADDR_BROADCAST,6666);
  return sendto(fd,packet,size,0,reinterpret_cast<sockaddr *>(&dst),sizeof(dst));
}
int datagram(int fd, uint8_t *packet, int size, uint32_t &ip) {
  sockaddr_in src = {};
  socklen_t len = sizeof(src);
  int n = recvfrom(fd,packet,size,0,reinterpret_cast<sockaddr *>(&src),&len);
  if (n<=0 || !local(src.sin_addr.s_addr)) return 0;
  ip = src.sin_addr.s_addr;
  return n;
}
int dial(uint32_t ip) {
  int fd = openSocket(SOCK_STREAM);
  if (fd<0) return -1;
  int enable = 1;
  setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&enable,sizeof(enable));
  auto dst = endpoint(ip,10000);
  if (connect(fd,reinterpret_cast<sockaddr *>(&dst),sizeof(dst))<0 && errno!=EINPROGRESS)
    release(fd);
  return fd;
}
int connected(int fd) {
  fd_set writable, errors;
  FD_ZERO(&writable);
  FD_ZERO(&errors);
  FD_SET(fd,&writable);
  FD_SET(fd,&errors);
  timeval zero = {};
  int n = select(fd+1,nullptr,&writable,&errors,&zero);
  if (n<=0) return n;
  int error = 0;
  socklen_t size = sizeof(error);
  if (FD_ISSET(fd,&errors) || getsockopt(fd,SOL_SOCKET,SO_ERROR,&error,&size)<0 || error)
    return -1;
  return 1;
}
int readSome(int fd, uint8_t *dst, int capacity) {
  int n = recv(fd,dst,capacity,0);
  if (n<0 && (errno==EWOULDBLOCK || errno==EAGAIN)) return 0;
  return n>0 ? n : -1;
}
bool writeFrame(int fd, const uint8_t *data, int size) {
  // A partial frame cannot be replaced on a TCP byte stream. The caller
  // drops that session on backpressure and resamples after reconnecting.
  return size>0 && send(fd,data,size,0)==size;
}
}  // namespace aidot::io
