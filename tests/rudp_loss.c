/*
 * Sends 500 packets through a relay that drops every fifth datagram, in both
 * directions, and checks that all of them arrive once and in order.
 *
 *   client  <-->  lossy relay (RELAY_PORT)  <-->  server (SERVER_PORT)
 */
#include <arpa/inet.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "rudp.h"
#include "sans.h"

#define SERVER_PORT 9441
#define RELAY_PORT 9440
#define PACKETS 500
#define DROP_EVERY 5

static void start_backend(void) {
  pthread_t thread;
  if (pthread_create(&thread, NULL, rudp_backend, NULL) != 0)
    exit(2);
}

static int bound_socket(int port) {
  struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(port)};
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int sock = socket(AF_INET, SOCK_DGRAM, 0);
  if (sock < 0 || bind(sock, (struct sockaddr*)&addr, sizeof(addr)) != 0)
    exit(2);
  return sock;
}

static void relay(int front, int report) {
  struct sockaddr_in client = {0}, server = {.sin_family = AF_INET, .sin_port = htons(SERVER_PORT)};
  server.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int back = socket(AF_INET, SOCK_DGRAM, 0);
  struct pollfd fds[2] = {{.fd = front, .events = POLLIN}, {.fd = back, .events = POLLIN}};
  char buf[2048];
  int seen = 0, dropped = 0, data = 0;

  while (poll(fds, 2, -1) > 0) {
    for (int i = 0; i < 2; i++) {
      if (!(fds[i].revents & POLLIN))
        continue;
      socklen_t clientLen = sizeof(client);
      int len = i == 0 ? recvfrom(front, buf, sizeof(buf), 0, (struct sockaddr*)&client, &clientLen)
                       : recvfrom(back, buf, sizeof(buf), 0, NULL, NULL);
      if (len <= 0)
        continue;

      /* The handshake gets through; losses start with the first data packet. */
      if (buf[0] == DAT)
        data = 1;
      if (data && ++seen % DROP_EVERY == 0) {
        dropped++;
        if (write(report, &dropped, sizeof(dropped)) < 0)
          exit(2);
        continue;
      }
      if (i == 0)
        sendto(back, buf, len, 0, (struct sockaddr*)&server, sizeof(server));
      else
        sendto(front, buf, len, 0, (struct sockaddr*)&client, sizeof(client));
    }
  }
}

static int serve(void) {
  start_backend();
  int sock = sans_accept("127.0.0.1", SERVER_PORT, IPPROTO_RUDP);
  char buf[64], want[64];

  for (int i = 0; i < PACKETS; i++) {
    int len = sans_recv_pkt(sock, buf, sizeof(buf) - 1);
    if (len < 0)
      return 1;
    buf[len] = '\0';
    snprintf(want, sizeof(want), "packet %d", i);
    if (strcmp(buf, want) != 0) {
      fprintf(stderr, "expected '%s', got '%s'\n", want, buf);
      return 1;
    }
  }
  sans_send_pkt(sock, "done", 4);
  pause();
  return 0;
}

static int send_all(void) {
  start_backend();
  int sock = sans_connect("127.0.0.1", RELAY_PORT, IPPROTO_RUDP);
  char buf[64];

  for (int i = 0; i < PACKETS; i++) {
    int len = snprintf(buf, sizeof(buf), "packet %d", i);
    if (sans_send_pkt(sock, buf, len) != len)
      return 1;
  }
  int len = sans_recv_pkt(sock, buf, sizeof(buf));
  return len == 4 && memcmp(buf, "done", 4) == 0 ? 0 : 1;
}

int main(void) {
  int report[2], status = 1, dropped = 0, last;
  if (pipe(report) != 0)
    return 2;
  int front = bound_socket(RELAY_PORT);
  alarm(60);

  pid_t server = fork();
  if (server == 0)
    _exit(serve());
  pid_t lossy = fork();
  if (lossy == 0) {
    relay(front, report[1]);
    _exit(2);
  }
  pid_t client = fork();
  if (client == 0)
    _exit(send_all());

  /* A wrong packet ends the server early; success leaves only the client to exit. */
  pid_t first = wait(&status);
  int ok = first == client && WIFEXITED(status) && WEXITSTATUS(status) == 0;
  kill(server, SIGKILL);
  kill(lossy, SIGKILL);
  kill(client, SIGKILL);
  close(report[1]);
  while (read(report[0], &last, sizeof(last)) == sizeof(last))
    dropped = last;

  printf("%s: %d packets sent, %d datagrams dropped on the way\n", ok ? "ok" : "FAILED", PACKETS, dropped);
  return ok && dropped > 0 ? 0 : 1;
}
