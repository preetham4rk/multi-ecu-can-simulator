#ifndef RTOS_SIM_H
#define RTOS_SIM_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define RTOS_MAX_TASKS 16

typedef void (*rtos_task_fn_t)(void *arg);

typedef struct {
    char           name[32];
    int            priority;      /* Higher = higher priority (1..5) */
    rtos_task_fn_t fn;
    void          *arg;
    uint64_t       exec_count;
    double         total_exec_ms;
    double         max_exec_ms;
    uint64_t       last_heartbeat_ms;
    bool           active;
    void          *os_handle;
} rtos_task_t;

typedef struct {
    void *os_lock;
} rtos_mutex_t;

typedef struct {
    void *os_sem;
} rtos_sem_t;

typedef struct {
    uint8_t     *buffer;
    size_t       item_size;
    size_t       capacity;
    size_t       head;
    size_t       tail;
    size_t       count;
    rtos_mutex_t lock;
    rtos_sem_t   sem_items;
} rtos_queue_t;

/* Task API */
int  rtos_task_create(rtos_task_t *task, const char *name, int priority, rtos_task_fn_t fn, void *arg);
void rtos_task_join(rtos_task_t *task);
void rtos_task_delay_ms(int ms);
void rtos_task_record_exec(rtos_task_t *task, double exec_ms);
void rtos_print_report(rtos_task_t *tasks, size_t count);

/* Mutex API */
int  rtos_mutex_init(rtos_mutex_t *m);
void rtos_mutex_lock(rtos_mutex_t *m);
void rtos_mutex_unlock(rtos_mutex_t *m);
void rtos_mutex_destroy(rtos_mutex_t *m);

/* Semaphore API */
int  rtos_sem_init(rtos_sem_t *s, int initial_count, int max_count);
bool rtos_sem_take(rtos_sem_t *s, int timeout_ms);
void rtos_sem_give(rtos_sem_t *s);
void rtos_sem_destroy(rtos_sem_t *s);

/* Queue API */
int  rtos_queue_init(rtos_queue_t *q, size_t item_size, size_t capacity);
bool rtos_queue_send(rtos_queue_t *q, const void *item);
bool rtos_queue_recv(rtos_queue_t *q, void *item, int timeout_ms);
void rtos_queue_destroy(rtos_queue_t *q);

/* High-res timer */
double rtos_now_ms(void);

#endif /* RTOS_SIM_H */
