#include "can_client.h"
#include <stdio.h>
#include <stdlib.h>

#define TIMEOUT_MS 500

typedef struct {
    uint16_t rpm;
    uint8_t  temp_c;
    uint8_t  engine_state;
    uint8_t  speed_kmh;
    uint8_t  abs_active;
    uint8_t  abs_fault_mask;
    uint8_t  gear;
    uint64_t last_engine_ms;
    uint64_t last_abs_ms;
    uint64_t last_trans_ms;
} dash_state_t;

int main(int argc, char **argv) {
    int max_ticks = (argc > 1) ? atoi(argv[1]) : 0;
    can_client_t client;
    if (can_client_init(&client, "DASH_ECU") < 0 ||
        can_client_connect(&client, "127.0.0.1", 5000) < 0) {
        fprintf(stderr, "[DASH_ECU] Failed to connect to CAN broker\n");
        return 1;
    }
    printf("[DASH_ECU] Connected to Virtual CAN Bus\n");

    uint64_t now = can_get_time_ms();
    dash_state_t d = {
        .last_engine_ms = now,
        .last_abs_ms = now,
        .last_trans_ms = now
    };

    int tick = 0;
    while (max_ticks == 0 || tick < max_ticks) {
        can_frame_t rx;
        int got = can_client_recv(&client, &rx, 50);
        now = can_get_time_ms();

        if (got > 0) {
            if (rx.id == CAN_ID_ENGINE_RPM && rx.dlc >= 6) {
                d.rpm = ((uint16_t)rx.data[0] << 8) | rx.data[1];
                d.temp_c = rx.data[2];
                d.engine_state = rx.data[5];
                d.last_engine_ms = now;
            } else if (rx.id == CAN_ID_WHEEL_SPEED && rx.dlc >= 8) {
                d.speed_kmh = rx.data[4];
                d.abs_active = rx.data[6];
                d.abs_fault_mask = rx.data[7];
                d.last_abs_ms = now;
            } else if (rx.id == CAN_ID_GEAR_STATUS && rx.dlc >= 1) {
                d.gear = rx.data[0];
                d.last_trans_ms = now;
            }
        }

        uint8_t timeout_mask = 0;
        if (now - d.last_engine_ms > TIMEOUT_MS) timeout_mask |= 0x01;
        if (now - d.last_abs_ms    > TIMEOUT_MS) timeout_mask |= 0x02;
        if (now - d.last_trans_ms  > TIMEOUT_MS) timeout_mask |= 0x04;

        uint8_t eng_warn = (d.engine_state == 3) ? 1 : ((d.engine_state == 4) ? 2 : 0);
        uint8_t abs_warn = (d.abs_fault_mask != 0) ? 2 : (d.abs_active ? 1 : 0);
        uint8_t sys_ok = (timeout_mask == 0 && eng_warn == 0 && abs_warn != 2) ? 1 : 0;

        uint8_t data[8] = {
            sys_ok,
            timeout_mask,
            eng_warn,
            abs_warn,
            (uint8_t)((d.rpm >> 8) & 0xFF),
            (uint8_t)(d.rpm & 0xFF),
            d.speed_kmh,
            d.gear
        };

        can_frame_t tx;
        can_frame_init(&tx, CAN_ID_DASHBOARD_STATUS, 8, data);
        if (can_client_send(&client, &tx) < 0) break;

        if (tick % 10 == 0) {
            printf("[DASH_ECU] RPM=%4u | SPD=%3u km/h | GEAR=%c | ENG_WARN=%u | ABS=%s | COMM_TO=0x%02X\n",
                   d.rpm, d.speed_kmh,
                   (d.gear == 0) ? 'N' : (char)('0' + d.gear),
                   eng_warn,
                   abs_warn == 2 ? "FAULT " : (abs_warn == 1 ? "ACTIVE" : "OK    "),
                   timeout_mask);
        }
        tick++;
    }

    can_client_disconnect(&client);
    return 0;
}
