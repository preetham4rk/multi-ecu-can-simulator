#ifndef CAN_FRAME_H
#define CAN_FRAME_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define CAN_MAX_DLC 8
#define CAN_FRAME_WIRE_SIZE 16 /* 4B id + 1B dlc + 1B flags + 2B reserved + 8B data */

/* Standard CAN IDs for the Multi-ECU Network */
#define CAN_ID_ENGINE_RPM       0x100
#define CAN_ID_WHEEL_SPEED      0x200
#define CAN_ID_GEAR_STATUS      0x300
#define CAN_ID_DASHBOARD_STATUS 0x400

/* Diagnostic / UDS CAN IDs (Phase 7) */
#define CAN_ID_UDS_REQ          0x7DF
#define CAN_ID_UDS_RESP_BASE    0x7E8

/* Frame flags */
#define CAN_FLAG_NONE           0x00
#define CAN_FLAG_EXTENDED       0x01
#define CAN_FLAG_RTR            0x02
#define CAN_FLAG_CORRUPTED      0x04

typedef struct {
    uint32_t id;
    uint8_t  dlc;
    uint8_t  flags;
    uint8_t  data[CAN_MAX_DLC];
    uint64_t timestamp_ms;
} can_frame_t;

typedef struct {
    uint32_t id;
    uint32_t mask;
    bool     enabled;
} can_filter_t;

void can_frame_init(can_frame_t *frame, uint32_t id, uint8_t dlc, const uint8_t *data);
int  can_frame_serialize(const can_frame_t *frame, uint8_t *buf, size_t buf_len);
int  can_frame_deserialize(const uint8_t *buf, size_t buf_len, can_frame_t *frame);
bool can_frame_match_filter(const can_frame_t *frame, const can_filter_t *filters, size_t num_filters);
int  can_frame_compare_priority(const can_frame_t *a, const can_frame_t *b);
void can_frame_log(const char *ecu_name, const char *dir, const can_frame_t *frame);

#endif /* CAN_FRAME_H */
