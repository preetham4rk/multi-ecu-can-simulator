#include "uds_isotp.h"
#include <string.h>

void dtc_init(dtc_manager_t *mgr) {
    if (!mgr) return;
    memset(mgr, 0, sizeof(*mgr));
    mgr->session = 0x01;
}

void dtc_set(dtc_manager_t *mgr, uint16_t code, uint8_t status) {
    if (!mgr) return;
    for (size_t i = 0; i < mgr->count; i++) {
        if (mgr->dtcs[i].code == code) {
            mgr->dtcs[i].status |= status;
            return;
        }
    }
    if (mgr->count < UDS_MAX_DTCS) {
        mgr->dtcs[mgr->count].code = code;
        mgr->dtcs[mgr->count].status = status;
        mgr->count++;
    }
}

void dtc_clear_all(dtc_manager_t *mgr) {
    if (!mgr) return;
    mgr->count = 0;
}

int isotp_encode_sf(const uint8_t *payload, uint8_t len, uint32_t can_id, can_frame_t *out) {
    if (!payload || !out || len == 0 || len > 7) return -1;
    uint8_t data[8] = {0};
    data[0] = (uint8_t)(0x00 | (len & 0x0F));
    memcpy(&data[1], payload, len);
    can_frame_init(out, can_id, 8, data);
    return 0;
}

int isotp_decode_sf(const can_frame_t *in, uint8_t *payload, uint8_t *len) {
    if (!in || !payload || !len || in->dlc < 2) return -1;
    uint8_t pci_type = (in->data[0] >> 4) & 0x0F;
    if (pci_type != 0x00) return -1;
    uint8_t sf_len = in->data[0] & 0x0F;
    if (sf_len == 0 || sf_len > 7 || sf_len >= in->dlc) return -1;
    memcpy(payload, &in->data[1], sf_len);
    *len = sf_len;
    return 0;
}

int isotp_send_payload(can_client_t *client, uint32_t tx_id, const uint8_t *payload, uint16_t len) {
    if (!client || !payload || len == 0 || len > ISOTP_MAX_PAYLOAD) return -1;
    if (len <= 7) {
        can_frame_t sf;
        if (isotp_encode_sf(payload, (uint8_t)len, tx_id, &sf) < 0) return -1;
        return can_client_send(client, &sf);
    }

    /* First Frame (FF): 0x1N NN + 6 bytes */
    uint8_t ff_data[8] = {0};
    ff_data[0] = (uint8_t)(0x10 | ((len >> 8) & 0x0F));
    ff_data[1] = (uint8_t)(len & 0xFF);
    memcpy(&ff_data[2], payload, 6);
    can_frame_t ff;
    can_frame_init(&ff, tx_id, 8, ff_data);
    if (can_client_send(client, &ff) < 0) return -1;

    /* Consecutive Frames (CF): 0x2N + up to 7 bytes, paced by STmin */
    uint16_t offset = 6;
    uint8_t seq = 1;
    uint8_t stmin_ms = 2;
    /* Check if a Flow Control (0x30) frame is already queued (non-blocking) */
    can_frame_t fc;
    if (can_client_recv(client, &fc, 0) > 0 && ((fc.data[0] >> 4) & 0x0F) == 0x03) {
        stmin_ms = (fc.data[2] > 0 && fc.data[2] < 50) ? fc.data[2] : 2;
    }
    while (offset < len) {
        can_sleep_ms(stmin_ms);
        uint8_t cf_data[8] = {0};
        cf_data[0] = (uint8_t)(0x20 | (seq & 0x0F));
        uint16_t chunk = len - offset;
        if (chunk > 7) chunk = 7;
        memcpy(&cf_data[1], &payload[offset], chunk);
        can_frame_t cf;
        can_frame_init(&cf, tx_id, 8, cf_data);
        if (can_client_send(client, &cf) < 0) return -1;
        offset += chunk;
        seq = (uint8_t)((seq + 1) & 0x0F);
    }
    return 0;
}

int isotp_recv_payload(can_client_t *client, uint32_t expected_rx_id, uint8_t *payload, uint16_t max_len, int timeout_ms) {
    if (!client || !payload || max_len == 0) return -1;
    can_frame_t rx;
    if (can_client_recv(client, &rx, timeout_ms) <= 0) return 0;
    if (rx.id != expected_rx_id) return 0;

    uint8_t pci = (rx.data[0] >> 4) & 0x0F;
    if (pci == 0x00) {
        uint8_t sf_len = 0;
        if (isotp_decode_sf(&rx, payload, &sf_len) < 0) return -1;
        return sf_len;
    }
    if (pci == 0x01) {
        uint16_t total_len = (uint16_t)(((rx.data[0] & 0x0F) << 8) | rx.data[1]);
        if (total_len > max_len) return -1;
        /* Send Flow Control (0x30: CTS, BS=0, STmin=2ms) */
        uint8_t fc_data[8] = {0x30, 0x00, 0x02, 0, 0, 0, 0, 0};
        can_frame_t fc_frame;
        can_frame_init(&fc_frame, CAN_ID_UDS_REQ, 8, fc_data);
        can_client_send(client, &fc_frame);
        uint16_t copied = (total_len < 6) ? total_len : 6;
        memcpy(payload, &rx.data[2], copied);
        while (copied < total_len) {
            if (can_client_recv(client, &rx, timeout_ms) <= 0) return -1;
            if (rx.id != expected_rx_id) continue;
            if (((rx.data[0] >> 4) & 0x0F) != 0x02) return -1;
            uint16_t chunk = total_len - copied;
            if (chunk > 7) chunk = 7;
            memcpy(&payload[copied], &rx.data[1], chunk);
            copied += chunk;
        }
        return (int)total_len;
    }
    return -1;
}

int uds_handle_request(dtc_manager_t *mgr, const uint8_t *req, uint16_t req_len,
                       uint8_t *resp, uint16_t max_resp) {
    if (!mgr || !req || req_len < 1 || !resp || max_resp < 3) return -1;
    uint8_t sid = req[0];

    if (sid == UDS_SID_DIAG_SESSION_CTRL && req_len >= 2) {
        mgr->session = req[1];
        resp[0] = (uint8_t)(sid + 0x40);
        resp[1] = req[1];
        return 2;
    }

    if (sid == UDS_SID_CLEAR_DTC) {
        dtc_clear_all(mgr);
        resp[0] = (uint8_t)(sid + 0x40);
        return 1;
    }

    if (sid == UDS_SID_READ_DTC && req_len >= 2) {
        uint8_t sub = req[1];
        resp[0] = (uint8_t)(sid + 0x40);
        resp[1] = sub;
        if (sub == 0x01) {
            resp[2] = 0x09;
            resp[3] = 0x00;
            resp[4] = (uint8_t)mgr->count;
            return 5;
        }
        if (sub == 0x02) {
            uint16_t idx = 2;
            for (size_t i = 0; i < mgr->count && (idx + 3) <= max_resp; i++) {
                resp[idx++] = (uint8_t)((mgr->dtcs[i].code >> 8) & 0xFF);
                resp[idx++] = (uint8_t)(mgr->dtcs[i].code & 0xFF);
                resp[idx++] = mgr->dtcs[i].status;
            }
            return (int)idx;
        }
    }

    if (sid == UDS_SID_READ_DID && req_len >= 3) {
        uint16_t did = (uint16_t)((req[1] << 8) | req[2]);
        if (did == 0xF190) { /* VIN - triggers multi-frame ISO-TP */
            const char *vin = "SIM-ECU-2026-0001";
            size_t vlen = strlen(vin);
            if (3 + vlen <= max_resp) {
                resp[0] = (uint8_t)(sid + 0x40);
                resp[1] = req[1];
                resp[2] = req[2];
                memcpy(&resp[3], vin, vlen);
                return (int)(3 + vlen);
            }
        }
    }

    resp[0] = UDS_SID_NEG_RESP;
    resp[1] = sid;
    resp[2] = 0x11;
    return 3;
}
