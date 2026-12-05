#include "can_client.h"
#include "uds_isotp.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CAN_ID_FAULT_INJECT 0x700

typedef struct {
    double   wheel_speed[4];
    double   true_veh_speed;
    double   est_veh_speed;
    double   slip[4];
    double   brake_pedal;
    double   brake_pressure;
    bool     abs_active;
    uint8_t  sensor_fault_mask;
    /* Coupled drivetrain inputs */
    uint16_t engine_rpm;
    uint8_t  engine_load;
    uint8_t  gear;
} abs_model_t;

static void abs_step(abs_model_t *m, dtc_manager_t *dtc, double dt_s, int tick) {
    static const double gear_ratios[5] = {0.0, 3.6, 2.2, 1.4, 1.0};
    double ratio = (m->gear <= 4) ? gear_ratios[m->gear] : 1.0;

    if (tick >= 50 && tick < 75) {
        m->brake_pedal = 85.0;
    } else {
        m->brake_pedal = 0.0;
    }

    /* Coupled propulsion from Engine RPM/Load & Transmission gear ratio */
    if (m->brake_pedal < 5.0 && m->engine_rpm > 600 && ratio > 0.0) {
        double drive_accel = (m->engine_load / 100.0) * ratio * 3.2;
        double drag = 0.008 * m->true_veh_speed * m->true_veh_speed * 0.1 + 0.15;
        m->true_veh_speed += (drive_accel - drag) * dt_s * 3.6;
        if (m->true_veh_speed > 160.0) m->true_veh_speed = 160.0;
        if (m->true_veh_speed < 0.0) m->true_veh_speed = 0.0;
    }

    double target_bp = m->brake_pedal / 100.0;
    if (m->abs_active) target_bp *= 0.45;
    m->brake_pressure += (target_bp - m->brake_pressure) * (1.0 - exp(-dt_s * 15.0));

    if (m->brake_pressure > 0.05) {
        double mu = m->abs_active ? 0.85 : 0.65;
        m->true_veh_speed -= mu * 9.81 * 3.6 * m->brake_pressure * dt_s;
        if (m->true_veh_speed < 0.0) m->true_veh_speed = 0.0;
    }

    for (int i = 0; i < 4; i++) {
        if (m->sensor_fault_mask & (1 << i)) {
            m->wheel_speed[i] = 0.0;
            dtc_set(dtc, DTC_ABS_WHEEL_FL, 0x09);
            continue;
        }
        double target_w = m->true_veh_speed;
        if (m->brake_pressure > 0.35 && (i == 0 || i == 1)) {
            target_w = m->true_veh_speed * (1.0 - 0.45 * m->brake_pressure);
        }
        m->wheel_speed[i] += (target_w - m->wheel_speed[i]) * (1.0 - exp(-dt_s * 12.0));
        if (m->wheel_speed[i] < 0.0) m->wheel_speed[i] = 0.0;
    }

    double max_healthy = 0.0, sum_healthy = 0.0;
    int healthy = 0;
    for (int i = 0; i < 4; i++) {
        if (!(m->sensor_fault_mask & (1 << i))) {
            if (m->wheel_speed[i] > max_healthy) max_healthy = m->wheel_speed[i];
            sum_healthy += m->wheel_speed[i];
            healthy++;
        }
    }
    if (healthy > 0) {
        m->est_veh_speed = (m->brake_pedal > 10.0) ? max_healthy : (sum_healthy / healthy);
    }

    const double eps = 1.0;
    double max_slip = 0.0;
    for (int i = 0; i < 4; i++) {
        if (m->sensor_fault_mask & (1 << i)) { m->slip[i] = 0.0; continue; }
        double denom = (m->est_veh_speed > eps) ? m->est_veh_speed : eps;
        double s = (m->est_veh_speed - m->wheel_speed[i]) / denom;
        if (s < 0.0) s = 0.0;
        if (s > 1.0) s = 1.0;
        m->slip[i] = s;
        if (s > max_slip) max_slip = s;
    }

    if (m->brake_pedal > 20.0 && max_slip > 0.20 && m->est_veh_speed > 5.0) {
        m->abs_active = true;
    } else if (m->brake_pedal <= 10.0 || max_slip < 0.10) {
        m->abs_active = false;
    }
}

int main(int argc, char **argv) {
    int max_ticks = (argc > 1) ? atoi(argv[1]) : 0;
    can_client_t client;
    if (can_client_init(&client, "ABS_ECU") < 0 ||
        can_client_connect(&client, "127.0.0.1", 5000) < 0) {
        fprintf(stderr, "[ABS_ECU] Failed to connect to CAN broker\n");
        return 1;
    }
    can_client_add_filter(&client, CAN_ID_ENGINE_RPM, 0x7FF);
    can_client_add_filter(&client, CAN_ID_GEAR_STATUS, 0x7FF);
    can_client_add_filter(&client, CAN_ID_UDS_REQ, 0x7FF);
    can_client_add_filter(&client, CAN_ID_FAULT_INJECT, 0x7FF);
    printf("[ABS_ECU] Connected to Virtual CAN Bus (50 ms cycle, UDS on 0x7DF/0x7E9)\n");

    abs_model_t model = { .gear = 1 };
    dtc_manager_t dtc;
    dtc_init(&dtc);
    int tick = 0;
    const int period_ms = 50;

    while (max_ticks == 0 || tick < max_ticks) {
        can_frame_t rx;
        while (can_client_recv(&client, &rx, 1) > 0) {
            if (rx.id == CAN_ID_ENGINE_RPM && rx.dlc >= 4) {
                model.engine_rpm = ((uint16_t)rx.data[0] << 8) | rx.data[1];
                model.engine_load = rx.data[3];
            } else if (rx.id == CAN_ID_GEAR_STATUS && rx.dlc >= 1) {
                model.gear = rx.data[0];
            } else if (rx.id == CAN_ID_FAULT_INJECT && rx.dlc >= 2 && rx.data[0] == 2) {
                model.sensor_fault_mask = rx.data[1];
            } else if (rx.id == CAN_ID_UDS_REQ) {
                uint8_t req[ISOTP_MAX_PAYLOAD], resp[ISOTP_MAX_PAYLOAD];
                uint8_t req_len = 0;
                if (isotp_decode_sf(&rx, req, &req_len) == 0) {
                    int rlen = uds_handle_request(&dtc, req, req_len, resp, sizeof(resp));
                    if (rlen > 0) isotp_send_payload(&client, CAN_ID_UDS_RESP_BASE + 1, resp, (uint16_t)rlen);
                }
            }
        }

        abs_step(&model, &dtc, period_ms / 1000.0, tick);

        double max_slip = 0.0;
        for (int i = 0; i < 4; i++) {
            if (model.slip[i] > max_slip) max_slip = model.slip[i];
        }

        uint8_t data[8] = {
            (uint8_t)(model.wheel_speed[0] + 0.5),
            (uint8_t)(model.wheel_speed[1] + 0.5),
            (uint8_t)(model.wheel_speed[2] + 0.5),
            (uint8_t)(model.wheel_speed[3] + 0.5),
            (uint8_t)(model.est_veh_speed + 0.5),
            (uint8_t)(max_slip * 100.0 + 0.5),
            model.abs_active ? 1 : 0,
            model.sensor_fault_mask
        };

        can_frame_t tx;
        can_frame_init(&tx, CAN_ID_WHEEL_SPEED, 8, data);
        if (can_client_send(&client, &tx) < 0) break;

        if (tick % 10 == 0) {
            printf("[ABS_ECU] V_est=%3u km/h FL=%3u FR=%3u Slip=%2u%% ABS=%s Fault=0x%02X\n",
                   data[4], data[0], data[1], data[5],
                   model.abs_active ? "ACTIVE" : "OFF   ",
                   model.sensor_fault_mask);
        }

        can_sleep_ms(period_ms);
        tick++;
    }

    can_client_disconnect(&client);
    return 0;
}
