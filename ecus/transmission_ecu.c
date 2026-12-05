#include "can_client.h"
#include "uds_isotp.h"
#include <stdio.h>
#include <stdlib.h>

typedef enum {
    GEAR_N = 0,
    GEAR_1 = 1,
    GEAR_2 = 2,
    GEAR_3 = 3,
    GEAR_4 = 4
} gear_t;

typedef struct {
    gear_t   gear;
    uint16_t engine_rpm;
    uint8_t  engine_load;
    uint8_t  vehicle_speed;
    bool     sensor_fault;
    uint8_t  mode; /* 0=NORMAL, 1=HIGH_LOAD, 2=LIMP */
} trans_model_t;

static void trans_step(trans_model_t *m) {
    if (m->sensor_fault) {
        m->mode = 2; /* Limp-home mode: hold Gear 2 */
        if (m->gear == GEAR_N) m->gear = GEAR_2;
        return;
    }

    m->mode = (m->engine_load > 65) ? 1 : 0;
    /* High load delays upshifts slightly (+8 km/h) */
    int load_offset = (m->mode == 1) ? 8 : 0;

    if (m->engine_rpm < 500 && m->vehicle_speed < 2) {
        m->gear = GEAR_N;
        return;
    }

    if (m->gear == GEAR_N && (m->engine_rpm >= 700 || m->vehicle_speed >= 2)) {
        m->gear = GEAR_1;
    }

    /* 4-speed automatic FSM with upshift/downshift hysteresis */
    switch (m->gear) {
        case GEAR_1:
            if (m->vehicle_speed >= (22 + load_offset) || m->engine_rpm >= 3800) {
                m->gear = GEAR_2;
            }
            break;
        case GEAR_2:
            if (m->vehicle_speed >= (45 + load_offset) || m->engine_rpm >= 4200) {
                m->gear = GEAR_3;
            } else if (m->vehicle_speed <= 15 && m->engine_rpm < 1500) {
                m->gear = GEAR_1;
            }
            break;
        case GEAR_3:
            if (m->vehicle_speed >= (70 + load_offset) || m->engine_rpm >= 4500) {
                m->gear = GEAR_4;
            } else if (m->vehicle_speed <= 35 && m->engine_rpm < 1800) {
                m->gear = GEAR_2;
            }
            break;
        case GEAR_4:
            if (m->vehicle_speed <= 58 && m->engine_rpm < 2000) {
                m->gear = GEAR_3;
            }
            break;
        default:
            break;
    }
}

int main(int argc, char **argv) {
    int max_ticks = (argc > 1) ? atoi(argv[1]) : 0;
    can_client_t client;
    if (can_client_init(&client, "TRANS_ECU") < 0 ||
        can_client_connect(&client, "127.0.0.1", 5000) < 0) {
        fprintf(stderr, "[TRANS_ECU] Failed to connect to CAN broker\n");
        return 1;
    }
    printf("[TRANS_ECU] Connected to Virtual CAN Bus (50 ms cycle)\n");

    can_client_add_filter(&client, CAN_ID_ENGINE_RPM, 0x7FF);
    can_client_add_filter(&client, CAN_ID_WHEEL_SPEED, 0x7FF);
    can_client_add_filter(&client, CAN_ID_UDS_REQ, 0x7FF);

    trans_model_t model = { .gear = GEAR_N };
    dtc_manager_t dtc;
    dtc_init(&dtc);
    int tick = 0;

    while (max_ticks == 0 || tick < max_ticks) {
        /* Drain available RX frames within 50 ms window */
        can_frame_t rx;
        int got = can_client_recv(&client, &rx, 50);
        if (got > 0) {
            if (rx.id == CAN_ID_UDS_REQ) {
                uint8_t req[ISOTP_MAX_PAYLOAD], resp[ISOTP_MAX_PAYLOAD];
                uint8_t req_len = 0;
                if (isotp_decode_sf(&rx, req, &req_len) == 0) {
                    int rlen = uds_handle_request(&dtc, req, req_len, resp, sizeof(resp));
                    if (rlen > 0) isotp_send_payload(&client, CAN_ID_UDS_RESP_BASE + 2, resp, (uint16_t)rlen);
                }
            } else if (rx.flags & CAN_FLAG_CORRUPTED) {
                model.sensor_fault = true;
                dtc_set(&dtc, DTC_CAN_COMM_TIMEOUT, 0x09);
            } else if (rx.id == CAN_ID_ENGINE_RPM && rx.dlc >= 4) {
                uint16_t rpm = ((uint16_t)rx.data[0] << 8) | rx.data[1];
                if (rpm > 8000) {
                    model.sensor_fault = true;
                } else {
                    model.engine_rpm = rpm;
                    model.engine_load = rx.data[3];
                    model.sensor_fault = false;
                }
            } else if (rx.id == CAN_ID_WHEEL_SPEED && rx.dlc >= 5) {
                uint8_t spd = rx.data[4];
                if (spd > 250) {
                    model.sensor_fault = true;
                } else {
                    model.vehicle_speed = spd;
                    model.sensor_fault = false;
                }
            }
        }

        trans_step(&model);

        uint8_t data[8] = {
            (uint8_t)model.gear,
            model.mode,
            model.sensor_fault ? 1 : 0,
            (uint8_t)((model.engine_rpm >> 8) & 0xFF),
            (uint8_t)(model.engine_rpm & 0xFF),
            model.vehicle_speed,
            0, 0
        };
        can_frame_t tx;
        can_frame_init(&tx, CAN_ID_GEAR_STATUS, 8, data);
        if (can_client_send(&client, &tx) < 0) break;

        if (tick % 10 == 0) {
            printf("[TRANS_ECU] Gear=%u Mode=%u RPM=%4u Spd=%3u km/h Fault=%u\n",
                   (unsigned)model.gear, model.mode, model.engine_rpm,
                   model.vehicle_speed, model.sensor_fault ? 1 : 0);
        }
        tick++;
    }

    can_client_disconnect(&client);
    return 0;
}
