#include "can_frame.h"
#include <stdio.h>
#include <string.h>

void can_frame_init(can_frame_t *frame, uint32_t id, uint8_t dlc, const uint8_t *data) {
    if (!frame) return;
    memset(frame, 0, sizeof(*frame));
    frame->id = id & 0x7FF; /* Standard 11-bit CAN ID */
    frame->dlc = (dlc > CAN_MAX_DLC) ? CAN_MAX_DLC : dlc;
    frame->flags = CAN_FLAG_NONE;
    if (data && frame->dlc > 0) {
        memcpy(frame->data, data, frame->dlc);
    }
}

int can_frame_serialize(const can_frame_t *frame, uint8_t *buf, size_t buf_len) {
    if (!frame || !buf || buf_len < CAN_FRAME_WIRE_SIZE) return -1;
    /* Big-endian 32-bit ID */
    buf[0] = (uint8_t)((frame->id >> 24) & 0xFF);
    buf[1] = (uint8_t)((frame->id >> 16) & 0xFF);
    buf[2] = (uint8_t)((frame->id >> 8) & 0xFF);
    buf[3] = (uint8_t)(frame->id & 0xFF);
    buf[4] = frame->dlc;
    buf[5] = frame->flags;
    buf[6] = 0;
    buf[7] = 0;
    memcpy(&buf[8], frame->data, CAN_MAX_DLC);
    return CAN_FRAME_WIRE_SIZE;
}

int can_frame_deserialize(const uint8_t *buf, size_t buf_len, can_frame_t *frame) {
    if (!buf || !frame || buf_len < CAN_FRAME_WIRE_SIZE) return -1;
    memset(frame, 0, sizeof(*frame));
    frame->id = ((uint32_t)buf[0] << 24) |
                ((uint32_t)buf[1] << 16) |
                ((uint32_t)buf[2] << 8)  |
                ((uint32_t)buf[3]);
    frame->dlc = buf[4];
    if (frame->dlc > CAN_MAX_DLC) frame->dlc = CAN_MAX_DLC;
    frame->flags = buf[5];
    memcpy(frame->data, &buf[8], CAN_MAX_DLC);
    return CAN_FRAME_WIRE_SIZE;
}

bool can_frame_match_filter(const can_frame_t *frame, const can_filter_t *filters, size_t num_filters) {
    if (!frame) return false;
    if (!filters || num_filters == 0) return true; /* No filters = accept all */
    bool any_enabled = false;
    for (size_t i = 0; i < num_filters; i++) {
        if (!filters[i].enabled) continue;
        any_enabled = true;
        if ((frame->id & filters[i].mask) == (filters[i].id & filters[i].mask)) {
            return true;
        }
    }
    return !any_enabled;
}

int can_frame_compare_priority(const can_frame_t *a, const can_frame_t *b) {
    if (!a || !b) return 0;
    /* Lower CAN ID = higher priority */
    if (a->id < b->id) return -1;
    if (a->id > b->id) return 1;
    return 0;
}

void can_frame_log(const char *ecu_name, const char *dir, const can_frame_t *frame) {
    if (!frame) return;
    printf("[%s] %s ID=0x%03X DLC=%u DATA=[",
           ecu_name ? ecu_name : "ECU",
           dir ? dir : "??",
           frame->id,
           frame->dlc);
    for (uint8_t i = 0; i < frame->dlc; i++) {
        printf("%02X%s", frame->data[i], (i + 1 < frame->dlc) ? " " : "");
    }
    printf("]\n");
}
