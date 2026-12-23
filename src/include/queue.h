#ifndef QUEUE_H
#define QUEUE_H
#include <stdint.h>
#include <semaphore.h>

/*  Each entry of the queue is a metadata block defined by the queue_entry_t structure.  *
 *  The structure documents the real in-memory size of the entry (stored elsewhere)      *
 *  and a pointer to the data that the entry holds.                                      */
typedef struct {
  unsigned int size;  /*  The number of bytes in the body    */
  void* body;         /*  A pointer to the actual body data  */
} queue_entry_t;

typedef struct {
  int socket;
  sem_t signal;          /*  A semaphore for signaling that an entry is available     */
  struct {
    unsigned int head;   /*  The index of the current head of the queue     */
    unsigned int tail;   /*  The index of the current tail of the queue     */
    unsigned int size;   /*  The maximum possible number of queue entries.  */
  };
  queue_entry_t entries[];  /*  The list of pointers to each queue entry in the queue  */
} queue_t;

queue_t* new_queue(int sock, int size);
void free_queue(queue_t* queue);

int safe_enqueue(queue_t* queue, void* body, unsigned int size);
unsigned int safe_dequeue(queue_t* queue, void* body, unsigned int size);
int unsafe_get(queue_t* queue, unsigned int idx, void** body);

int register_queue(queue_t* queue);

#endif
