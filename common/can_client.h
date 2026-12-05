#ifndef CAN_CLIENT_H
#define CAN_CLIENT_H

#include "can_frame.h"
#include <stdbool.h>
#include <stddef.h>

#define CAN_MAX_FILTERS 16

typedef struct {
    int          sock;
    char         ecu_name[32];
    bool         connected;
    can_filter_t filters[CAN_MAX_FILTERS];
    size_t       num_filters;
} can_client_t;

int  can_client_init(can_client_t *client, const char *ecu_name);
int  can_client_connect(can_client_t *client, const char *host, int port);
void can_client_disconnect(can_client_t *client);
int  can_client_add_filter(can_client_t *client, uint32_t id, uint32_t mask);
int  can_client_send(can_client_t *client, const can_frame_t *frame);
/* Returns 1 if frame received, 0 on timeout, -1 on error/disconnect */
int  can_client_recv(can_client_t *client, can_frame_t *frame, int timeout_ms);
uint64_t can_get_time_ms(void);
void can_sleep_ms(int ms);

#endif /* CAN_CLIENT_H */
