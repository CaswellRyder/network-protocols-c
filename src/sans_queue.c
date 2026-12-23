#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <semaphore.h>
#include "include/queue.h"

static pthread_mutex_t queueLock = PTHREAD_MUTEX_INITIALIZER;

/*  This course implements a  simple ring buffer queue in which all  entries are described  *
 *  in place within a flat array.  Entries are dequeued from the "head" index of the queue  *
 *  by moving the head to the next index.  Entries are enqueued into the array at "tail" -  *
 *  which is enumerated as the "head" plus the "count" of entries currently in the queue.   *
 *                                                                                          *
 *  Any counter that falls off the end of the flat array simply wraps back around to index  *
 *  zero.  As a consequence, no matter where "head" is located, the queue can always store  *
 *  up to N entries, where N is the size of the queue.                                      */

/* ----------------------------- CAUTION ------------------------------- *
 *  This queue must allocate  space and copy new entries on enqueue and  *
 *  free entries  on dequeue rather  than simply  assigning  the passed  * 
 *  pointer to the structure. Otherwise, the caller function could free  *
 *  the data out from under the queue resulting in a race condition.     *
 * --------------------------------------------------------------------- */


/*  safe_enqueue - Thread safe enqueue function that ensures the queue has space in a thread safe *
 *                 manner before moving the body into the tail of the queue.                      *
 *    body - A caller provided pointer to the data to be moved into the queue.                    *
 *    size - The number of bytes provided by the caller in the body argument.                     *
 *  Returns - The number of entries in the queue after enqueue, or 0 on error.                    */
int safe_enqueue(queue_t* queue, void* body, unsigned int size) {
  if (queue == NULL || body == NULL || size == 0)
    return 0;

  void* copy = malloc(size);
  if (copy == NULL)
    return 0;
  memcpy(copy, body, size);

  sem_wait(&queue->signal);
  pthread_mutex_lock(&queueLock);

  queue->entries[queue->tail].body = copy;
  queue->entries[queue->tail].size = size;
  queue->tail = (queue->tail + 1) % queue->size;
  int count;
  if (queue->tail > queue->head)
    count = queue->tail - queue->head;
  else if (queue->tail < queue->head)
    count = queue->size - queue->head + queue->tail;
  else
    count = queue->size;

  pthread_mutex_unlock(&queueLock);
  return count;
}

/*  safe_dequeue - Thread safe dequeue function that ensures the queue has entries in a thread safe *
 *                 manner before removing an entry from the head of the queue.                      *
 *    body - A caller provided pointer to the address that the entry should be copied into.         *
 *  Returns - The number of bytes copied from the queue into 'body'.                                */
unsigned int safe_dequeue(queue_t* queue, void* body, unsigned int size) {
  if (queue == NULL || body == NULL)
    return 0;

  pthread_mutex_lock(&queueLock);

  queue_entry_t* entry = &queue->entries[queue->head];
  if (entry->body == NULL) {
    pthread_mutex_unlock(&queueLock);
    return 0;
  }

  unsigned int len = entry->size;
  if (len > size)
    len = size;
  memcpy(body, entry->body, len);
  free(entry->body);
  entry->body = NULL;
  entry->size = 0;
  queue->head = (queue->head + 1) % queue->size;

  pthread_mutex_unlock(&queueLock);
  sem_post(&queue->signal);
  return len;
}

/*  unsafe_get - Gets a pointer to a given  entry in  the queue based on the index from the head.  *
 *               This  function is unsafe as it gives  callers direct access to the queue with no  *
 *               guarentee that the data will not be dequeued, and potentially changed by another  *
 *               thread.                                                                           *
 *     idx - Index of the requested entry (idx 0 corresponds with "head" NOT the underlying array) *
 *    body - A caller provided pointer to a void*, this argument acts as a return for the body     *
 *           pointer.                                                                              *
 *  Returns - The size of the data associated with the returned pointer or 0 on error.             */
int unsafe_get(queue_t* queue, unsigned int idx, void** body) {
  if (queue == NULL || body == NULL || idx >= queue->size)
    return 0;

  queue_entry_t* entry = &queue->entries[(queue->head + idx) % queue->size];
  if (entry->body == NULL)
    return 0;

  *body = entry->body;
  return entry->size;
}

/*  new_queue - Allocate and initialize a new, empty queue on the heap.  The socket associated  *
 *              with the new queue is stored in the newly created queue structure.              *
 *     sock - The descriptor for the socket associated with the fresh queue.                    *
 *     size - The maximum size of the queue when filled.                                        *
 *  Returns - A pointer to the newly allocated queue.                                           */
queue_t* new_queue(int sock, int size) {
  if (size <= 0)
    return NULL;

  queue_t* queue = malloc(sizeof(queue_t) + size * sizeof(queue_entry_t));
  if (queue == NULL)
    return NULL;

  if (sem_init(&queue->signal, 0, size) != 0) {
    free(queue);
    return NULL;
  }

  queue->socket = sock;
  queue->head = 0;
  queue->tail = 0;
  queue->size = size;
  for (int i = 0; i < size; i++) {
    queue->entries[i].body = NULL;
    queue->entries[i].size = 0;
  }

  return queue;
}

/*  free_queue - Deallocate memory associated with a queue after verifying that it is a valid  *
 *               queue pointer.                                                                *
 *    queue - The pointer to the queue to be freed.                                            *
 *  Returns - 0 on success, -1 on failure.                                                     */
void free_queue(queue_t* queue) {
  if (queue == NULL)
    return;

  for (unsigned int i = 0; i < queue->size; i++)
    free(queue->entries[i].body);

  sem_destroy(&queue->signal);
  free(queue);
}
