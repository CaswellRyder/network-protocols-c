#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netdb.h>
#include <unistd.h>

#include "include/sans.h"
#include "include/rudp.h"
#include "include/queue.h"

#define MAX_SOCKETS 10

typedef struct {
  int sock;
  struct sockaddr_storage addr;
  socklen_t addrLen;
  queue_t* queue;
  int seq;
} rudp_conn_t;

static rudp_conn_t rudpConns[MAX_SOCKETS];

static void save_conn(int sock, struct sockaddr_storage* addr, socklen_t addrLen, queue_t* queue) {
  int slot = -1;
  for (int i = 0; i < MAX_SOCKETS; i++) {
    if (rudpConns[i].addrLen > 0 && rudpConns[i].sock == sock) {
      slot = i;
      break;
    }
    if (slot < 0 && rudpConns[i].addrLen == 0)
      slot = i;
  }
  if (slot < 0)
    return;

  rudpConns[slot].sock = sock;
  rudpConns[slot].addr = *addr;
  rudpConns[slot].addrLen = addrLen;
  rudpConns[slot].queue = queue;
  rudpConns[slot].seq = 0;
}

int sans_get_conn(int sock, struct sockaddr** addr, socklen_t* addrLen) {
  for (int i = 0; i < MAX_SOCKETS; i++) {
    if (rudpConns[i].addrLen > 0 && rudpConns[i].sock == sock) {
      *addr = (struct sockaddr*)&rudpConns[i].addr;
      *addrLen = rudpConns[i].addrLen;
      return 0;
    }
  }
  return -1;
}

queue_t* sans_get_queue(int sock) {
  for (int i = 0; i < MAX_SOCKETS; i++)
    if (rudpConns[i].addrLen > 0 && rudpConns[i].sock == sock)
      return rudpConns[i].queue;

  return NULL;
}

int* sans_get_seq(int sock) {
  for (int i = 0; i < MAX_SOCKETS; i++)
    if (rudpConns[i].addrLen > 0 && rudpConns[i].sock == sock)
      return &rudpConns[i].seq;

  return NULL;
}

static int rudp_connect(const char* host, int port) {
  struct addrinfo hints = {0}, *results, *addr;
  struct sockaddr_storage from = {0};
  socklen_t fromLen;
  struct timeval timeout = { .tv_usec = 20000 };
  rudp_packet_t pkt = {0}, reply = {0};
  queue_t* queue;
  char portStr[12];
  int sock = -1;

  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_DGRAM;
  hints.ai_protocol = IPPROTO_UDP;
  snprintf(portStr, sizeof(portStr), "%d", port);

  if (getaddrinfo(host, portStr, &hints, &results) != 0)
    return -1;

  for (addr = results; addr != NULL; addr = addr->ai_next) {
    sock = socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
    if (sock >= 0)
      break;
  }
  if (sock < 0) {
    freeaddrinfo(results);
    return -1;
  }

  setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

  pkt.type = SYN;
  while (1) {
    sendto(sock, &pkt, sizeof(pkt), 0, addr->ai_addr, addr->ai_addrlen);
    fromLen = sizeof(from);
    if (recvfrom(sock, &reply, sizeof(reply), 0, (struct sockaddr*)&from, &fromLen) >= 0 &&
        reply.type == (SYN | ACK))
      break;
  }

  queue = new_queue(sock, SWND_SIZE);
  save_conn(sock, &from, fromLen, queue);
  register_queue(queue);
  pkt.type = ACK;
  sendto(sock, &pkt, sizeof(pkt), 0, (struct sockaddr*)&from, fromLen);

  timeout.tv_usec = 0;
  setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  freeaddrinfo(results);
  return sock;
}

static int rudp_accept(const char* iface, int port) {
  struct addrinfo hints = {0}, *results, *addr;
  struct sockaddr_storage from = {0}, other = {0};
  socklen_t fromLen, otherLen;
  struct timeval timeout = { .tv_usec = 20000 };
  rudp_packet_t pkt = {0}, reply = {0};
  queue_t* queue;
  char portStr[12];
  int sock = -1, opt = 1;

  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_DGRAM;
  hints.ai_protocol = IPPROTO_UDP;
  hints.ai_flags = AI_PASSIVE;
  snprintf(portStr, sizeof(portStr), "%d", port);

  if (getaddrinfo(iface, portStr, &hints, &results) != 0)
    return -1;

  for (addr = results; addr != NULL; addr = addr->ai_next) {
    sock = socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
    if (sock < 0)
      continue;

    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    if (bind(sock, addr->ai_addr, addr->ai_addrlen) == 0)
      break;

    sans_disconnect(sock);
    sock = -1;
  }

  freeaddrinfo(results);
  if (sock < 0)
    return -1;

  while (1) {
    fromLen = sizeof(from);
    if (recvfrom(sock, &reply, sizeof(reply), 0, (struct sockaddr*)&from, &fromLen) >= 0 &&
        (reply.type & SYN))
      break;
  }

  queue = new_queue(sock, SWND_SIZE);
  save_conn(sock, &from, fromLen, queue);
  register_queue(queue);
  setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

  pkt.type = SYN | ACK;
  while (1) {
    sendto(sock, &pkt, sizeof(pkt), 0, (struct sockaddr*)&from, fromLen);
    otherLen = sizeof(other);
    if (recvfrom(sock, &reply, sizeof(reply), 0, (struct sockaddr*)&other, &otherLen) >= 0 &&
        reply.type == ACK)
      break;
  }

  timeout.tv_usec = 0;
  setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  return sock;
}

int sans_connect(const char* host, int port, int protocol) {
  if (protocol == IPPROTO_RUDP)
    return rudp_connect(host, port);
  if (protocol != IPPROTO_TCP)
    return -1;

  struct addrinfo hints = {0}, *results, *addr;
  char portStr[12];
  int sock = -1;

  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  snprintf(portStr, sizeof(portStr), "%d", port);

  if (getaddrinfo(host, portStr, &hints, &results) != 0)
    return -1;

  for (addr = results; addr != NULL; addr = addr->ai_next) {
    sock = socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
    if (sock < 0)
      continue;

    if (connect(sock, addr->ai_addr, addr->ai_addrlen) == 0)
      break;

    sans_disconnect(sock);
    sock = -1;
  }

  freeaddrinfo(results);
  return sock;
}

int sans_accept(const char* iface, int port, int protocol) {
  if (protocol == IPPROTO_RUDP)
    return rudp_accept(iface, port);
  if (protocol != IPPROTO_TCP)
    return -1;

  struct addrinfo hints = {0}, *results, *addr;
  char portStr[12];
  int sock = -1, opt = 1;

  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_PASSIVE;
  snprintf(portStr, sizeof(portStr), "%d", port);

  if (getaddrinfo(iface, portStr, &hints, &results) != 0)
    return -1;

  for (addr = results; addr != NULL; addr = addr->ai_next) {
    sock = socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
    if (sock < 0)
      continue;

    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    if (bind(sock, addr->ai_addr, addr->ai_addrlen) == 0 && listen(sock, MAX_SOCKETS) == 0)
      break;

    sans_disconnect(sock);
    sock = -1;
  }

  freeaddrinfo(results);
  if (sock < 0)
    return -1;

  return accept(sock, NULL, NULL);
}

int sans_disconnect(int socket) {
  for (int i = 0; i < MAX_SOCKETS; i++)
    if (rudpConns[i].addrLen > 0 && rudpConns[i].sock == socket)
      rudpConns[i].addrLen = 0;

  return close(socket);
}
