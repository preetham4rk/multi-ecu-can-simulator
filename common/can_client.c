#include "can_client.h"
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#pragma comment(lib, "ws2_32.lib")
static bool g_wsa_initialized = false;
#else
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <time.h>
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR (-1)
#define closesocket close
#endif

int can_client_init(can_client_t *client, const char *ecu_name) {
    if (!client) return -1;
    memset(client, 0, sizeof(*client));
    client->sock = (int)INVALID_SOCKET;
    if (ecu_name) {
        snprintf(client->ecu_name, sizeof(client->ecu_name), "%s", ecu_name);
    } else {
        snprintf(client->ecu_name, sizeof(client->ecu_name), "ECU");
    }
#ifdef _WIN32
    if (!g_wsa_initialized) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            return -1;
        }
        g_wsa_initialized = true;
    }
#endif
    return 0;
}

int can_client_connect(can_client_t *client, const char *host, int port) {
    if (!client || !host) return -1;
    int sock = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (sock == (int)INVALID_SOCKET) return -1;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, host, &addr.sin_addr) <= 0) {
        closesocket(sock);
        return -1;
    }

    if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) == SOCKET_ERROR) {
        closesocket(sock);
        return -1;
    }

    client->sock = sock;
    client->connected = true;
    return 0;
}

void can_client_disconnect(can_client_t *client) {
    if (!client) return;
    if (client->connected && client->sock != (int)INVALID_SOCKET) {
        closesocket(client->sock);
    }
    client->sock = (int)INVALID_SOCKET;
    client->connected = false;
}

int can_client_add_filter(can_client_t *client, uint32_t id, uint32_t mask) {
    if (!client || client->num_filters >= CAN_MAX_FILTERS) return -1;
    client->filters[client->num_filters].id = id;
    client->filters[client->num_filters].mask = mask;
    client->filters[client->num_filters].enabled = true;
    client->num_filters++;
    return 0;
}

int can_client_send(can_client_t *client, const can_frame_t *frame) {
    if (!client || !client->connected || !frame) return -1;
    uint8_t buf[CAN_FRAME_WIRE_SIZE];
    if (can_frame_serialize(frame, buf, sizeof(buf)) < 0) return -1;

    int total = 0;
    while (total < CAN_FRAME_WIRE_SIZE) {
        int sent = send(client->sock, (const char *)(buf + total), CAN_FRAME_WIRE_SIZE - total, 0);
        if (sent <= 0) {
            client->connected = false;
            return -1;
        }
        total += sent;
    }
    return 0;
}

int can_client_recv(can_client_t *client, can_frame_t *frame, int timeout_ms) {
    if (!client || !client->connected || !frame) return -1;

    while (1) {
        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(client->sock, &readfds);

        struct timeval tv;
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;

        int sel = select(client->sock + 1, &readfds, NULL, NULL, (timeout_ms >= 0) ? &tv : NULL);
        if (sel < 0) {
            client->connected = false;
            return -1;
        }
        if (sel == 0) {
            return 0; /* Timeout */
        }

        uint8_t buf[CAN_FRAME_WIRE_SIZE];
        int total = 0;
        while (total < CAN_FRAME_WIRE_SIZE) {
            int n = recv(client->sock, (char *)(buf + total), CAN_FRAME_WIRE_SIZE - total, 0);
            if (n <= 0) {
                client->connected = false;
                return -1;
            }
            total += n;
        }

        if (can_frame_deserialize(buf, sizeof(buf), frame) < 0) {
            return -1;
        }
        frame->timestamp_ms = can_get_time_ms();

        /* Apply local CAN acceptance filters */
        if (can_frame_match_filter(frame, client->filters, client->num_filters)) {
            return 1;
        }
        /* If filtered out and timeout_ms == 0, return 0; otherwise loop */
        if (timeout_ms == 0) return 0;
    }
}

uint64_t can_get_time_ms(void) {
#ifdef _WIN32
    return (uint64_t)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
#endif
}

void can_sleep_ms(int ms) {
    if (ms <= 0) return;
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    usleep((useconds_t)ms * 1000);
#endif
}
