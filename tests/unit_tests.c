#include "can_frame.h"
#include "uds_isotp.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_can_frame_roundtrip(void) {
    uint8_t payload[8] = {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0};
    can_frame_t tx, rx;
    can_frame_init(&tx, 0x100, 8, payload);

    uint8_t wire[CAN_FRAME_WIRE_SIZE];
    assert(can_frame_serialize(&tx, wire, sizeof(wire)) == CAN_FRAME_WIRE_SIZE);
    assert(can_frame_deserialize(wire, sizeof(wire), &rx) == CAN_FRAME_WIRE_SIZE);
    assert(rx.id == 0x100);
    assert(rx.dlc == 8);
    assert(memcmp(rx.data, payload, 8) == 0);
}

static void test_can_priority_and_filter(void) {
    can_frame_t high, low;
    can_frame_init(&high, 0x100, 4, NULL);
    can_frame_init(&low,  0x400, 4, NULL);
    assert(can_frame_compare_priority(&high, &low) < 0);
    assert(can_frame_compare_priority(&low, &high) > 0);

    can_filter_t f = { .id = 0x100, .mask = 0x7FF, .enabled = true };
    assert(can_frame_match_filter(&high, &f, 1) == true);
    assert(can_frame_match_filter(&low,  &f, 1) == false);
}

static void test_uds_and_isotp(void) {
    dtc_manager_t mgr;
    dtc_init(&mgr);
    dtc_set(&mgr, DTC_ENGINE_OVERHEAT, 0x09);
    assert(mgr.count == 1);

    uint8_t req[3] = { UDS_SID_READ_DTC, 0x01, 0xFF };
    can_frame_t frame;
    assert(isotp_encode_sf(req, 3, CAN_ID_UDS_REQ, &frame) == 0);

    uint8_t dec[7];
    uint8_t dec_len = 0;
    assert(isotp_decode_sf(&frame, dec, &dec_len) == 0);
    assert(dec_len == 3 && memcmp(dec, req, 3) == 0);

    uint8_t resp[8];
    int rlen = uds_handle_request(&mgr, dec, dec_len, resp, sizeof(resp));
    assert(rlen == 5);
    assert(resp[0] == 0x59 && resp[4] == 1);

    uint8_t clr[1] = { UDS_SID_CLEAR_DTC };
    rlen = uds_handle_request(&mgr, clr, 1, resp, sizeof(resp));
    assert(rlen == 1 && resp[0] == 0x54);
    assert(mgr.count == 0);
}

int main(void) {
    test_can_frame_roundtrip();
    test_can_priority_and_filter();
    test_uds_and_isotp();
    printf("[UNIT_TESTS] All C unit tests PASSED!\n");
    return 0;
}
