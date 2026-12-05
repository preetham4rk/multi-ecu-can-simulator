#include "rtos_sim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <semaphore.h>
#include <time.h>
#include <unistd.h>
#endif

double rtos_now_ms(void) {
#ifdef _WIN32
    static LARGE_INTEGER freq = {0};
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart * 1000.0 / (double)freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
#endif
}

void rtos_task_delay_ms(int ms) {
    if (ms <= 0) return;
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    usleep((useconds_t)ms * 1000);
#endif
}

#ifdef _WIN32
static DWORD WINAPI win_task_trampoline(LPVOID param) {
    rtos_task_t *t = (rtos_task_t *)param;
    t->fn(t->arg);
    t->active = false;
    return 0;
}
#else
static void *posix_task_trampoline(void *param) {
    rtos_task_t *t = (rtos_task_t *)param;
    t->fn(t->arg);
    t->active = false;
    return NULL;
}
#endif

int rtos_task_create(rtos_task_t *task, const char *name, int priority, rtos_task_fn_t fn, void *arg) {
    if (!task || !fn) return -1;
    memset(task, 0, sizeof(*task));
    snprintf(task->name, sizeof(task->name), "%s", name ? name : "TASK");
    task->priority = priority;
    task->fn = fn;
    task->arg = arg;
    task->active = true;
    task->last_heartbeat_ms = (uint64_t)rtos_now_ms();

#ifdef _WIN32
    HANDLE h = CreateThread(NULL, 0, win_task_trampoline, task, 0, NULL);
    if (!h) return -1;
    int win_prio = THREAD_PRIORITY_NORMAL;
    if (priority >= 4) win_prio = THREAD_PRIORITY_HIGHEST;
    else if (priority == 3) win_prio = THREAD_PRIORITY_ABOVE_NORMAL;
    else if (priority <= 1) win_prio = THREAD_PRIORITY_BELOW_NORMAL;
    SetThreadPriority(h, win_prio);
    task->os_handle = (void *)h;
#else
    pthread_t *pt = malloc(sizeof(pthread_t));
    if (!pt) return -1;
    if (pthread_create(pt, NULL, posix_task_trampoline, task) != 0) {
        free(pt);
        return -1;
    }
    task->os_handle = (void *)pt;
#endif
    return 0;
}

void rtos_task_join(rtos_task_t *task) {
    if (!task || !task->os_handle) return;
#ifdef _WIN32
    WaitForSingleObject((HANDLE)task->os_handle, INFINITE);
    CloseHandle((HANDLE)task->os_handle);
#else
    pthread_t *pt = (pthread_t *)task->os_handle;
    pthread_join(*pt, NULL);
    free(pt);
#endif
    task->os_handle = NULL;
}

void rtos_task_record_exec(rtos_task_t *task, double exec_ms) {
    if (!task) return;
    task->exec_count++;
    task->total_exec_ms += exec_ms;
    if (exec_ms > task->max_exec_ms) task->max_exec_ms = exec_ms;
    task->last_heartbeat_ms = (uint64_t)rtos_now_ms();
}

void rtos_print_report(rtos_task_t *tasks, size_t count) {
    printf("\n=== RTOS Task Timing & Scheduling Report ===\n");
    printf("%-18s | Prio | Runs  | Avg(ms) | Max(ms)\n", "Task");
    printf("-------------------+------+-------+---------+--------\n");
    for (size_t i = 0; i < count; i++) {
        double avg = tasks[i].exec_count ? (tasks[i].total_exec_ms / tasks[i].exec_count) : 0.0;
        printf("%-18s |  %2d  | %5llu | %7.3f | %6.3f\n",
               tasks[i].name, tasks[i].priority,
               (unsigned long long)tasks[i].exec_count, avg, tasks[i].max_exec_ms);
    }
    printf("============================================\n");
}

int rtos_mutex_init(rtos_mutex_t *m) {
    if (!m) return -1;
#ifdef _WIN32
    CRITICAL_SECTION *cs = malloc(sizeof(CRITICAL_SECTION));
    if (!cs) return -1;
    InitializeCriticalSection(cs);
    m->os_lock = cs;
#else
    pthread_mutex_t *pm = malloc(sizeof(pthread_mutex_t));
    if (!pm) return -1;
    pthread_mutex_init(pm, NULL);
    m->os_lock = pm;
#endif
    return 0;
}

void rtos_mutex_lock(rtos_mutex_t *m) {
    if (!m || !m->os_lock) return;
#ifdef _WIN32
    EnterCriticalSection((CRITICAL_SECTION *)m->os_lock);
#else
    pthread_mutex_lock((pthread_mutex_t *)m->os_lock);
#endif
}

void rtos_mutex_unlock(rtos_mutex_t *m) {
    if (!m || !m->os_lock) return;
#ifdef _WIN32
    LeaveCriticalSection((CRITICAL_SECTION *)m->os_lock);
#else
    pthread_mutex_unlock((pthread_mutex_t *)m->os_lock);
#endif
}

void rtos_mutex_destroy(rtos_mutex_t *m) {
    if (!m || !m->os_lock) return;
#ifdef _WIN32
    DeleteCriticalSection((CRITICAL_SECTION *)m->os_lock);
    free(m->os_lock);
#else
    pthread_mutex_destroy((pthread_mutex_t *)m->os_lock);
    free(m->os_lock);
#endif
    m->os_lock = NULL;
}

int rtos_sem_init(rtos_sem_t *s, int initial_count, int max_count) {
    if (!s) return -1;
#ifdef _WIN32
    HANDLE h = CreateSemaphore(NULL, initial_count, max_count, NULL);
    if (!h) return -1;
    s->os_sem = (void *)h;
#else
    (void)max_count;
    sem_t *ps = malloc(sizeof(sem_t));
    if (!ps) return -1;
    sem_init(ps, 0, (unsigned int)initial_count);
    s->os_sem = ps;
#endif
    return 0;
}

bool rtos_sem_take(rtos_sem_t *s, int timeout_ms) {
    if (!s || !s->os_sem) return false;
#ifdef _WIN32
    DWORD w = (timeout_ms < 0) ? INFINITE : (DWORD)timeout_ms;
    return WaitForSingleObject((HANDLE)s->os_sem, w) == WAIT_OBJECT_0;
#else
    (void)timeout_ms;
    return sem_wait((sem_t *)s->os_sem) == 0;
#endif
}

void rtos_sem_give(rtos_sem_t *s) {
    if (!s || !s->os_sem) return;
#ifdef _WIN32
    ReleaseSemaphore((HANDLE)s->os_sem, 1, NULL);
#else
    sem_post((sem_t *)s->os_sem);
#endif
}

void rtos_sem_destroy(rtos_sem_t *s) {
    if (!s || !s->os_sem) return;
#ifdef _WIN32
    CloseHandle((HANDLE)s->os_sem);
#else
    sem_destroy((sem_t *)s->os_sem);
    free(s->os_sem);
#endif
    s->os_sem = NULL;
}

int rtos_queue_init(rtos_queue_t *q, size_t item_size, size_t capacity) {
    if (!q || item_size == 0 || capacity == 0) return -1;
    memset(q, 0, sizeof(*q));
    q->buffer = calloc(capacity, item_size);
    if (!q->buffer) return -1;
    q->item_size = item_size;
    q->capacity = capacity;
    rtos_mutex_init(&q->lock);
    rtos_sem_init(&q->sem_items, 0, (int)capacity);
    return 0;
}

bool rtos_queue_send(rtos_queue_t *q, const void *item) {
    if (!q || !item) return false;
    rtos_mutex_lock(&q->lock);
    if (q->count >= q->capacity) {
        rtos_mutex_unlock(&q->lock);
        return false;
    }
    memcpy(q->buffer + q->tail * q->item_size, item, q->item_size);
    q->tail = (q->tail + 1) % q->capacity;
    q->count++;
    rtos_mutex_unlock(&q->lock);
    rtos_sem_give(&q->sem_items);
    return true;
}

bool rtos_queue_recv(rtos_queue_t *q, void *item, int timeout_ms) {
    if (!q || !item) return false;
    if (!rtos_sem_take(&q->sem_items, timeout_ms)) return false;
    rtos_mutex_lock(&q->lock);
    memcpy(item, q->buffer + q->head * q->item_size, q->item_size);
    q->head = (q->head + 1) % q->capacity;
    q->count--;
    rtos_mutex_unlock(&q->lock);
    return true;
}

void rtos_queue_destroy(rtos_queue_t *q) {
    if (!q) return;
    free(q->buffer);
    rtos_mutex_destroy(&q->lock);
    rtos_sem_destroy(&q->sem_items);
    q->buffer = NULL;
}
