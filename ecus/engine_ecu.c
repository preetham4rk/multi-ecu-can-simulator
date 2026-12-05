#include "can_client.h"
#include "uds_isotp.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CAN_ID_FAULT_INJECT 0x700

typedef enum {
    ENGINE_OFF = 0,
    ENGINE_IDLE = 1,
    ENGINE_RUNNING = 2,
    ENGINE_OVERHEAT = 3,
    ENGINE_FAULT = 4
} engine_state_t;

typedef struct {
    engine_state_t state;
    double throttle_pct;
    double rpm;
    double torque_nm;
    double temp_c;
    double load_pct;
    bool   rpm_sensor_fault;
    bool   temp_sensor_fault;
} engine_model_t;

static const char *state_name(engine_state_t s) {
    switch (s) {
        case ENGINE_OFF:      return "OFF";
        case ENGINE_IDLE:     return "IDLE";
        case ENGINE_RUNNING:  return "RUNNING";
        case ENGINE_OVERHEAT: return "OVERHEAT";
        case ENGINE_FAULT:    return "FAULT";
        default:              return "UNKNOWN";
    }
}

static void engine_step(engine_model_t *m, dtc_manager_t *dtc, double dt_s, int tick) {
    if (tick < 5) {
        m->throttle_pct = 0.0;
        m->state = ENGINE_OFF;
    } else if (tick < 20) {
        m->throttle_pct = 0.0;
        if (m->state == ENGINE_OFF) m->state = ENGINE_IDLE;
    } else if (tick < 70) {
        m->throttle_pct = 20.0 + (tick - 20) * 1.4;
        if (m->throttle_pct > 85.0) m->throttle_pct = 85.0;
    } else if (tick < 120) {
        m->throttle_pct = 35.0;
    } else if (tick < 160) {
        m->throttle_pct = 75.0;
    } else {
        m->throttle_pct = 25.0 + 15.0 * sin(tick * 0.1);
    }

    if (m->rpm_sensor_fault || m->temp_sensor_fault) {
        m->state = ENGINE_FAULT;
        if (m->rpm_sensor_fault) {
            m->rpm = 0.0;
            dtc_set(dtc, DTC_ENGINE_RPM_SENSOR, 0x09);
        }
        if (m->temp_sensor_fault) {
            m->temp_c = 135.0;
            dtc_set(dtc, DTC_ENGINE_OVERHEAT, 0x09);
        }
        return;
    }

    if (m->state == ENGINE_OFF) {
        m->rpm += (0.0 - m->rpm) * 0.2;
        m->torque_nm = 0.0;
        m->load_pct = 0.0;
        m->temp_c += (25.0 - m->temp_c) * 0.02 * dt_s;
        return;
    }

    /* Torque curve (peak ~240 Nm around 3500 RPM) & drivetrain load */
    double norm_rpm = (m->rpm - 3500.0) / 3000.0;
    double max_torque = 240.0 * (1.0 - 0.35 * norm_rpm * norm_rpm);
    if (max_torque < 80.0) max_torque = 80.0;
    m->torque_nm = (m->throttle_pct / 100.0) * max_torque;

    double target_rpm = 800.0 + (m->throttle_pct / 100.0) * 5200.0;
    m->rpm += (target_rpm - m->rpm) * (1.0 - exp(-dt_s * 3.5));

    double target_load = (m->torque_nm / max_torque) * 100.0;
    m->load_pct += (target_load - m->load_pct) * (1.0 - exp(-dt_s * 4.0));

    double heat_gen = (m->rpm / 6000.0) * 1.8 + (m->load_pct / 100.0) * 1.2;
    double cooling = (m->temp_c - 25.0) * 0.022;
    m->temp_c += (heat_gen - cooling) * dt_s * 5.0;
    if (m->temp_c < 25.0) m->temp_c = 25.0;
    if (m->temp_c > 130.0) m->temp_c = 130.0;

    if (m->temp_c >= 110.0) {
        m->state = ENGINE_OVERHEAT;
        dtc_set(dtc, DTC_ENGINE_OVERHEAT, 0x09);
    } else if (m->throttle_pct > 2.0 || m->rpm > 1000.0) {
        m->state = ENGINE_RUNNING;
    } else {
        m->state = ENGINE_IDLE;
    }
}

int main(int argc, char **argv) {
    int max_ticks = (argc > 1) ? atoi(argv[1]) : 0;
    can_client_t client;
    if (can_client_init(&client, "ENGINE_ECU") < 0 ||
        can_client_connect(&client, "127.0.0.1", 5000) < 0) {
        fprintf(stderr, "[ENGINE_ECU] Failed to connect to CAN broker\n");
        return 1;
    }
    can_client_add_filter(&client, CAN_ID_UDS_REQ, 0x7FF);
    can_client_add_filter(&client, CAN_ID_FAULT_INJECT, 0x7FF);

    printf("[ENGINE_ECU] Connected to Virtual CAN Bus (50 ms cycle, UDS on 0x7DF/0x7E8)\n");

    engine_model_t model = { .state = ENGINE_OFF, .temp_c = 25.0 };
    dtc_manager_t dtc;
    dtc_init(&dtc);

    int tick = 0;
    const int period_ms = 50;
    while (max_ticks == 0 || tick < max_ticks) {
        /* Poll for UDS or Fault-Injection frames */
        can_frame_t rx;
        while (can_client_recv(&client, &rx, 1) > 0) {
            if (rx.id == CAN_ID_UDS_REQ) {
                uint8_t req[ISOTP_MAX_PAYLOAD], resp[ISOTP_MAX_PAYLOAD];
                uint8_t req_len = 0;
                if (isotp_decode_sf(&rx, req, &req_len) == 0) {
                    int rlen = uds_handle_request(&dtc, req, req_len, resp, sizeof(resp));
                    if (rlen > 0) {
                        isotp_send_payload(&client, CAN_ID_UDS_RESP_BASE, resp, (uint16_t)rlen);
                    }
                }
            } else if (rx.id == CAN_ID_FAULT_INJECT && rx.dlc >= 2 && rx.data[0] == 1) {
                model.rpm_sensor_fault  = (rx.data[1] == 1);
                model.temp_sensor_fault = (rx.data[1] == 2);
            }
        }

        engine_step(&model, &dtc, period_ms / 1000.0, tick);

        uint16_t rpm_u16 = (uint16_t)(model.rpm + 0.5);
        uint8_t temp_u8 = (uint8_t)(model.temp_c + 0.5);
        uint8_t load_u8 = (uint8_t)(model.load_pct + 0.5);
        uint8_t thr_u8  = (uint8_t)(model.throttle_pct + 0.5);

        uint8_t data[8] = {
            (uint8_t)((rpm_u16 >> 8) & 0xFF), (uint8_t)(rpm_u16 & 0xFF),
            temp_u8, load_u8, thr_u8, (uint8_t)model.state,
            (model.rpm_sensor_fault || model.temp_sensor_fault) ? 1 : 0, 0
        };

        can_frame_t tx;
        can_frame_init(&tx, CAN_ID_ENGINE_RPM, 8, data);
        if (can_client_send(&client, &tx) < 0) break;

        if (tick % 10 == 0) {
            printf("[ENGINE_ECU] State=%-8s RPM=%4u Temp=%3uC Load=%3u%% Thr=%3u%%\n",
                   state_name(model.state), rpm_u16, temp_u8, load_u8, thr_u8);
        }

        can_sleep_ms(period_ms);
        tick++;
    }

    can_client_disconnect(&client);
    return 0;
}
