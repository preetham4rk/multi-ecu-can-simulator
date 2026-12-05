#ifndef UDS_ISOTP_H
#define UDS_ISOTP_H

#include "can_frame.h"
#include "can_client.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define UDS_MAX_DTCS 16
#define ISOTP_MAX_PAYLOAD 64

/* UDS Service IDs */
#define UDS_SID_DIAG_SESSION_CTRL 0x10
#define UDS_SID_CLEAR_DTC         0x14
#define UDS_SID_READ_DTC          0x19
#define UDS_SID_READ_DID          0x22
#define UDS_SID_NEG_RESP          0x7F

/* Common DTCs (SAE J2012) */
#define DTC_ENGINE_OVERHEAT       0x0217 /* P0217 */
#define DTC_ENGINE_RPM_SENSOR     0x0335 /* P0335 */
#define DTC_ABS_WHEEL_FL          0x0035 /* C0035 */
#define DTC_CAN_COMM_TIMEOUT      0x0100 /* U0100 */

typedef struct {
    uint16_t code;
    uint8_t  status; /* bit0: testFailed, bit3: confirmedDTC */
} dtc_entry_t;

typedef struct {
    dtc_entry_t dtcs[UDS_MAX_DTCS];
    size_t      count;
    uint8_t     session; /* 0x01=Default, 0x03=Extended */
} dtc_manager_t;

void dtc_init(dtc_manager_t *mgr);
void dtc_set(dtc_manager_t *mgr, uint16_t code, uint8_t status);
void dtc_clear_all(dtc_manager_t *mgr);

/* ISO-TP Single-Frame encode/decode */
int isotp_encode_sf(const uint8_t *payload, uint8_t len, uint32_t can_id, can_frame_t *out);
int isotp_decode_sf(const can_frame_t *in, uint8_t *payload, uint8_t *len);

/* ISO-TP Multi-Frame send/receive over can_client_t */
int isotp_send_payload(can_client_t *client, uint32_t tx_id, const uint8_t *payload, uint16_t len);
int isotp_recv_payload(can_client_t *client, uint32_t expected_rx_id, uint8_t *payload, uint16_t max_len, int timeout_ms);

/* Process a UDS request and build a UDS response payload */
int uds_handle_request(dtc_manager_t *mgr, const uint8_t *req, uint16_t req_len,
                       uint8_t *resp, uint16_t max_resp);

#endif /* UDS_ISOTP_H */
