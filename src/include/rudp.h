#ifndef RUDP_H
#define RUDP_H

#define DAT 0
#define SYN 1
#define ACK 2
#define FIN 4

#ifndef SWND_SIZE    /*  Defines the default size of the send window */
#define SWND_SIZE 20 /*  used in projects 7 and 8.                   */
#endif


typedef struct {
  char type;
  int seqnum;
  char payload[];
} rudp_packet_t;

#endif
