/*
 * Actual FreeRTOS Kernel Firmware Target (Win32 / POSIX Simulator Port)
 * Build with FreeRTOS-Kernel sources + portable/MSVC-MingW (or Posix) + common/.
 */
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "can_client.h"
#include "uds_isotp.h"
#include <stdio.h>

static QueueHandle_t     xTxQueue = NULL;
static SemaphoreHandle_t xStateMutex = NULL;
static can_client_t      g_can;
static dtc_manager_t     g_dtc;
static uint16_t          g_rpm = 800;
static volatile uint32_t g_deadline_misses = 0;

static void vControlTask(void *pvParameters) {
    (void)pvParameters;
    TickType_t xLastWakeTime = xTaskGetTickCount();
    const TickType_t xPeriod = pdMS_TO_TICKS(50);

    for (;;) {
        TickType_t xStart = xTaskGetTickCount();
        if (xSemaphoreTake(xStateMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
            g_rpm = (g_rpm >= 5000) ? 800 : (uint16_t)(g_rpm + 150);
            uint8_t data[8] = {(uint8_t)(g_rpm >> 8), (uint8_t)(g_rpm & 0xFF), 88, 40, 30, 2, 0, 0};
            can_frame_t f;
            can_frame_init(&f, CAN_ID_ENGINE_RPM, 8, data);
            xQueueSend(xTxQueue, &f, 0);
            xSemaphoreGive(xStateMutex);
        }
        if ((xTaskGetTickCount() - xStart) > xPeriod) {
            g_deadline_misses++;
        }
        vTaskDelayUntil(&xLastWakeTime, xPeriod);
    }
}

static void vCanTxTask(void *pvParameters) {
    (void)pvParameters;
    can_frame_t f;
    for (;;) {
        if (xQueueReceive(xTxQueue, &f, portMAX_DELAY) == pdTRUE) {
            can_client_send(&g_can, &f);
        }
    }
}

static void vCanRxDiagTask(void *pvParameters) {
    (void)pvParameters;
    can_frame_t rx;
    for (;;) {
        if (can_client_recv(&g_can, &rx, 20) > 0 && rx.id == CAN_ID_UDS_REQ) {
            uint8_t req[ISOTP_MAX_PAYLOAD], resp[ISOTP_MAX_PAYLOAD];
            uint8_t req_len = 0;
            if (isotp_decode_sf(&rx, req, &req_len) == 0) {
                int rlen = uds_handle_request(&g_dtc, req, req_len, resp, sizeof(resp));
                if (rlen > 0) isotp_send_payload(&g_can, CAN_ID_UDS_RESP_BASE, resp, (uint16_t)rlen);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

int main(void) {
    can_client_init(&g_can, "FREERTOS_ECU");
    can_client_connect(&g_can, "127.0.0.1", 5000);
    dtc_init(&g_dtc);

    xTxQueue = xQueueCreate(32, sizeof(can_frame_t));
    xStateMutex = xSemaphoreCreateMutex();

    xTaskCreate(vControlTask,   "Control",   configMINIMAL_STACK_SIZE * 2, NULL, 4, NULL);
    xTaskCreate(vCanTxTask,     "CanTx",     configMINIMAL_STACK_SIZE * 2, NULL, 3, NULL);
    xTaskCreate(vCanRxDiagTask, "CanRxDiag", configMINIMAL_STACK_SIZE * 2, NULL, 3, NULL);

    vTaskStartScheduler();
    return 0;
}
