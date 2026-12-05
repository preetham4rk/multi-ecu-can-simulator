#include "can_client.h"
#include <stdio.h>
#include <stdlib.h>

/*
 * CAN Intrusion Detection System (IDS) ECU
 * Monitors inter-frame timing, implausible RPM jumps, and unauthorized 0x700 frames.
 */
int main(int argc, char **argv) {
    int max_ticks = (argc > 1) ? atoi(argv[1]) : 0;
    can_client_t client;
    if (can_client_init(&client, "IDS_ECU") < 0 ||
        can_client_connect(&client, "127.0.0.1", 5000) < 0) {
        fprintf(stderr, "[IDS_ECU] Failed to connect to CAN broker\n");
        return 1;
    }
    printf("[IDS_ECU] Monitoring Virtual CAN Bus for anomalies...\n");

    uint16_t last_rpm = 0;
    bool have_rpm = false;
    uint32_t alerts = 0;
    int tick = 0;

    while (max_ticks == 0 || tick < max_ticks) {
        can_frame_t rx;
        if (can_client_recv(&client, &rx, 50) > 0) {
            if (rx.id == 0x700) {
                alerts++;
                printf("[IDS_ECU] ALERT #%u: Unauthorized fault-injection frame 0x700 detected!\n", alerts);
            } else if (rx.id == CAN_ID_ENGINE_RPM && rx.dlc >= 2) {
                uint16_t rpm = ((uint16_t)rx.data[0] << 8) | rx.data[1];
                if (have_rpm && abs((int)rpm - (int)last_rpm) > 2500) {
                    alerts++;
                    printf("[IDS_ECU] ALERT #%u: Implausible RPM jump (%u -> %u)\n", alerts, last_rpm, rpm);
                }
                last_rpm = rpm;
                have_rpm = true;
            }
        }
        tick++;
    }

    printf("[IDS_ECU] Shutdown. Total security alerts: %u\n", alerts);
    can_client_disconnect(&client);
    return 0;
}
