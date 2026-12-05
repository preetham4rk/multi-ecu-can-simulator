#include "can_client.h"
#include "rtos_sim.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    volatile bool running;
    can_client_t  client;
    rtos_mutex_t  state_mutex;
    rtos_queue_t  tx_queue;
    rtos_task_t   tasks[4];
    uint16_t      rpm;
    uint32_t      rx_count;
    uint32_t      wdg_warnings;
} rtos_ecu_ctx_t;

static void control_task(void *arg) {
    rtos_ecu_ctx_t *ctx = (rtos_ecu_ctx_t *)arg;
    while (ctx->running) {
        double t0 = rtos_now_ms();
        rtos_mutex_lock(&ctx->state_mutex);
        ctx->rpm = (ctx->rpm >= 5000) ? 800 : (uint16_t)(ctx->rpm + 150);
        uint16_t rpm = ctx->rpm;
        rtos_mutex_unlock(&ctx->state_mutex);

        uint8_t data[8] = {(uint8_t)(rpm >> 8), (uint8_t)(rpm & 0xFF), 88, 40, 30, 2, 0, 0};
        can_frame_t f;
        can_frame_init(&f, CAN_ID_ENGINE_RPM, 8, data);
        rtos_queue_send(&ctx->tx_queue, &f);

        rtos_task_record_exec(&ctx->tasks[0], rtos_now_ms() - t0);
        rtos_task_delay_ms(50);
    }
}

static void can_tx_task(void *arg) {
    rtos_ecu_ctx_t *ctx = (rtos_ecu_ctx_t *)arg;
    can_frame_t f;
    while (ctx->running) {
        if (rtos_queue_recv(&ctx->tx_queue, &f, 50)) {
            double t0 = rtos_now_ms();
            can_client_send(&ctx->client, &f);
            rtos_task_record_exec(&ctx->tasks[1], rtos_now_ms() - t0);
        }
    }
}

static void can_rx_task(void *arg) {
    rtos_ecu_ctx_t *ctx = (rtos_ecu_ctx_t *)arg;
    can_frame_t rx;
    while (ctx->running) {
        double t0 = rtos_now_ms();
        if (can_client_recv(&ctx->client, &rx, 50) > 0) {
            rtos_mutex_lock(&ctx->state_mutex);
            ctx->rx_count++;
            rtos_mutex_unlock(&ctx->state_mutex);
        }
        rtos_task_record_exec(&ctx->tasks[2], rtos_now_ms() - t0);
    }
}

static void watchdog_task(void *arg) {
    rtos_ecu_ctx_t *ctx = (rtos_ecu_ctx_t *)arg;
    while (ctx->running) {
        double t0 = rtos_now_ms();
        uint64_t now = (uint64_t)t0;
        for (int i = 0; i < 3; i++) {
            if (ctx->tasks[i].active && (now - ctx->tasks[i].last_heartbeat_ms > 500)) {
                ctx->wdg_warnings++;
            }
        }
        rtos_task_record_exec(&ctx->tasks[3], rtos_now_ms() - t0);
        rtos_task_delay_ms(100);
    }
}

int main(int argc, char **argv) {
    int duration_ms = (argc > 1) ? atoi(argv[1]) : 2000;
    rtos_ecu_ctx_t ctx = { .running = true, .rpm = 800 };

    if (can_client_init(&ctx.client, "RTOS_ECU") < 0 ||
        can_client_connect(&ctx.client, "127.0.0.1", 5000) < 0) {
        fprintf(stderr, "[RTOS_ECU] Failed to connect to CAN broker\n");
        return 1;
    }

    rtos_mutex_init(&ctx.state_mutex);
    rtos_queue_init(&ctx.tx_queue, sizeof(can_frame_t), 32);

    rtos_task_create(&ctx.tasks[0], "ControlTask",  4, control_task,  &ctx);
    rtos_task_create(&ctx.tasks[1], "CanTxTask",    3, can_tx_task,   &ctx);
    rtos_task_create(&ctx.tasks[2], "CanRxTask",    3, can_rx_task,   &ctx);
    rtos_task_create(&ctx.tasks[3], "WatchdogTask", 5, watchdog_task, &ctx);

    rtos_task_delay_ms(duration_ms);
    ctx.running = false;

    for (int i = 0; i < 4; i++) rtos_task_join(&ctx.tasks[i]);

    rtos_print_report(ctx.tasks, 4);
    printf("[RTOS_ECU] Watchdog warnings: %u | RX frames: %u\n", ctx.wdg_warnings, ctx.rx_count);

    rtos_queue_destroy(&ctx.tx_queue);
    rtos_mutex_destroy(&ctx.state_mutex);
    can_client_disconnect(&ctx.client);
    return 0;
}
