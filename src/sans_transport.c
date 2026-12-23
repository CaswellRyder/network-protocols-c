#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/socket.h>
#include "include/rudp.h"
#include "include/queue.h"

#define PKT_LEN 1400

int sans_get_conn(int sock, struct sockaddr** addr, socklen_t* addrLen);
queue_t* sans_get_queue(int sock);
int* sans_get_seq(int sock);
int sans_queue_packet(queue_t* queue, rudp_packet_t* pkt, int size);
int sans_read_packet(int sock, rudp_packet_t* pkt, int size);

int sans_send_pkt(int socket, const char* buf, int len) {
  queue_t* queue = sans_get_queue(socket);
  if (queue == NULL)
    return sendto(socket, buf, len, 0, NULL, 0);

  if (len > PKT_LEN)
    len = PKT_LEN;

  rudp_packet_t* pkt = malloc(sizeof(rudp_packet_t) + len);
  if (pkt == NULL)
    return -1;

  pkt->type = DAT;
  memcpy(pkt->payload, buf, len);

  int count = sans_queue_packet(queue, pkt, sizeof(rudp_packet_t) + len);
  free(pkt);
  if (count == 0)
    return -1;

  return len;
}

int sans_recv_pkt(int socket, char* buf, int len) {
  int* seq = sans_get_seq(socket);
  if (seq == NULL)
    return recvfrom(socket, buf, len, 0, NULL, NULL);

  struct sockaddr* addr = NULL;
  socklen_t addrLen = 0;
  rudp_packet_t ack = {0};
  int recvLen;

  rudp_packet_t* pkt = malloc(sizeof(rudp_packet_t) + PKT_LEN);
  if (pkt == NULL)
    return -1;

  sans_get_conn(socket, &addr, &addrLen);
  ack.type = ACK;

  while (1) {
    recvLen = sans_read_packet(socket, pkt, sizeof(rudp_packet_t) + PKT_LEN);
    if (recvLen < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
      free(pkt);
      return -1;
    }
    if (recvLen <= 0) {
      usleep(1000);
      continue;
    }
    if (recvLen < (int)sizeof(rudp_packet_t) || pkt->type != DAT)
      continue;
    if (pkt->seqnum == *seq)
      break;

    ack.seqnum = *seq - 1;
    sendto(socket, &ack, sizeof(ack), 0, addr, addrLen);
  }

  ack.seqnum = *seq;
  sendto(socket, &ack, sizeof(ack), 0, addr, addrLen);
  (*seq)++;

  recvLen -= sizeof(rudp_packet_t);
  if (recvLen > len)
    recvLen = len;
  memcpy(buf, pkt->payload, recvLen);
  free(pkt);
  return recvLen;
}
