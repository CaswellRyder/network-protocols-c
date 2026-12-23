#include <stdlib.h>
#include <unistd.h>
#include <time.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>
#include "include/rudp.h"
#include "include/queue.h"

#define PKT_LEN 1400
#define TIMEOUT 20000

static unsigned int sent = 0;
static unsigned int base = 0;
static unsigned int nextSeq = 0;
static queue_t* sendQueue = NULL;
static queue_t* recvQueue = NULL;
static pthread_mutex_t backendLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t queueSpace = PTHREAD_COND_INITIALIZER;

int sans_get_conn(int sock, struct sockaddr** addr, socklen_t* addrLen);

int register_queue(queue_t* queue) {
  pthread_mutex_lock(&backendLock);
  if (recvQueue != NULL)
    free_queue(recvQueue);
  recvQueue = NULL;
  sendQueue = queue;
  sent = 0;
  base = 0;
  nextSeq = 0;
  pthread_cond_broadcast(&queueSpace);
  pthread_mutex_unlock(&backendLock);
  return 0;
}

int sans_queue_packet(queue_t* queue, rudp_packet_t* pkt, int size) {
  int count = 0;
  pthread_mutex_lock(&backendLock);
  while (queue == sendQueue && nextSeq - base >= queue->size)
    pthread_cond_wait(&queueSpace, &backendLock);

  if (queue == sendQueue) {
    pkt->seqnum = nextSeq;
    count = safe_enqueue(queue, pkt, size);
    if (count > 0)
      nextSeq++;
  }
  pthread_mutex_unlock(&backendLock);
  return count;
}

int sans_read_packet(int sock, rudp_packet_t* pkt, int size) {
  int len = 0;
  pthread_mutex_lock(&backendLock);
  if (recvQueue != NULL && recvQueue->entries[recvQueue->head].body != NULL)
    len = safe_dequeue(recvQueue, pkt, size);
  if (len == 0 && sent == base)
    len = recvfrom(sock, pkt, size, MSG_DONTWAIT, NULL, NULL);
  pthread_mutex_unlock(&backendLock);
  return len;
}

static long long now_us(void) {
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return now.tv_sec * 1000000LL + now.tv_nsec / 1000;
}

static int wait_reply(int sock, rudp_packet_t* reply, long long deadline) {
  struct timeval timeout = {0};
  timeout.tv_usec = deadline - now_us();
  if (timeout.tv_usec <= 0)
    return -1;

  setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  return recvfrom(sock, reply, sizeof(rudp_packet_t) + PKT_LEN, 0, NULL, NULL);
}

/*  Asynchronous runner for the sans protocol driver.  This function  *
 *  is responsible for checking for packets in the `send_window` and  *
 *  handling the transmission of these packets in a reliable manner.  *
 *  (i.e. Stop-and-Wait or Go-Back-N)                                 */
void* rudp_backend(void* unused) {
  char acked[sizeof(rudp_packet_t) + PKT_LEN];
  long long deadline = 0;
  rudp_packet_t* reply = malloc(sizeof(rudp_packet_t) + PKT_LEN);
  void* body = NULL;
  struct sockaddr* addr = NULL;
  socklen_t addrLen = 0;
  int sock, len;

  if (reply == NULL)
    return NULL;

  while (1) {
    /* ---- Background worker code ---- */
    pthread_mutex_lock(&backendLock);
    if (sendQueue == NULL || base == nextSeq ||
        sans_get_conn(sendQueue->socket, &addr, &addrLen) < 0) {
      pthread_mutex_unlock(&backendLock);
      usleep(1000);
      continue;
    }

    sock = sendQueue->socket;
    if (sent == base || now_us() >= deadline) {
      sent = base;
      deadline = 0;
    }
    while (sent != nextSeq &&
           (len = unsafe_get(sendQueue, sent - base, &body)) > 0) {
      sendto(sock, body, len, 0, addr, addrLen);
      sent++;
    }
    if (deadline == 0)
      deadline = now_us() + TIMEOUT;

    queue_t* queue = sendQueue;
    pthread_mutex_unlock(&backendLock);

    len = wait_reply(sock, reply, deadline);

    pthread_mutex_lock(&backendLock);
    if (queue != sendQueue || len < (int)sizeof(rudp_packet_t)) {
      if (len < 0)
        deadline = 0;
      pthread_mutex_unlock(&backendLock);
      continue;
    }
    if (reply->type == DAT) {
      if (recvQueue == NULL)
        recvQueue = new_queue(sock, sendQueue->size);
      if (recvQueue != NULL && recvQueue->entries[recvQueue->tail].body == NULL)
        safe_enqueue(recvQueue, reply, len);
    }
    else if (reply->type == ACK && reply->seqnum >= (int)base && reply->seqnum < (int)sent) {
      while ((int)base <= reply->seqnum) {
        safe_dequeue(sendQueue, acked, sizeof(acked));
        base++;
      }
      pthread_cond_broadcast(&queueSpace);
      deadline = now_us() + TIMEOUT;
    }

    pthread_mutex_unlock(&backendLock);
    /*----------------------------------*/
  }

  return NULL;
}
