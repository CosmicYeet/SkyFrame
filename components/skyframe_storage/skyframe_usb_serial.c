/* The log on the native USB port, as a serial port next to the USB drive: for when the UART
   connector can't be reached. Open it at any speed (idf.py -p COMx monitor, PuTTY, ...): each
   time a terminal opens it, the log starts over from SkyFrame's start, then follows live.
   Nothing sent to it is read. */
#include "skyframe_sd.h"
#include "skyframe_log.h"
#include "tinyusb.h"
#include "tinyusb_cdc_acm.h"
#include "tusb.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include "esp_heap_caps.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "usb_serial";
#define CHUNK 512
#define SETTLE_MS 300   /* a terminal opening sets the speed and DTR together: replay once */

static TaskHandle_t task;
static volatile bool replay, opened, started;
static bool dtr_was;

static void open_seen(void)
{
    replay = true;
    if (task) xTaskNotifyGive(task);
}
/* Any terminal sets the line speed when it opens it; most raise DTR too (idf.py monitor
   keeps DTR low, so the speed counts as well). Both run in the TinyUSB task. */
static void line_state(int itf, cdcacm_event_t *e)
{
    (void)itf;
    bool dtr = e->line_state_changed_data.dtr;
    if (dtr && !dtr_was) open_seen();
    dtr_was = dtr;
}
static void line_coding(int itf, cdcacm_event_t *e) { (void)itf; (void)e; open_seen(); }

static size_t send(const char *text, size_t n) { return tinyusb_cdcacm_write_queue(TINYUSB_CDC_ACM_0, (const uint8_t *)text, n); }

static void forward(void *arg)
{
    char *in = arg, *out = in + CHUNK / 2;   /* CHUNK / 2 + CHUNK bytes, in PSRAM */
    uint64_t pos = sf_log_end();
    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(250));
        if (!tud_mounted()) {   /* no computer: nothing to keep up with */
            pos = sf_log_end();
            opened = replay = false;
            continue;
        }
        if (replay) {
            vTaskDelay(pdMS_TO_TICKS(SETTLE_MS));
            replay = false;
            opened = true;
            tud_cdc_n_write_clear(0);   /* whatever was waiting from before is stale */
            pos = 0;
            char head[96];
            int k = snprintf(head, sizeof(head), "\r\n--- SkyFrame v%s: the log from the start ---\r\n", esp_app_get_description()->version);
            if (k > 0) send(head, (size_t)k);
        }
        for (;;) {
            uint32_t room = tud_cdc_n_write_available(0);
            if (room < 64) break;   /* the computer isn't reading (no terminal open): wait */
            uint64_t start;
            size_t n = sf_log_read(pos, in, room / 2 < CHUNK / 2 ? room / 2 : CHUNK / 2, &start);
            if (start > pos) {      /* fell out of the ring before it could be sent */
                char gap[64];
                int k = snprintf(gap, sizeof(gap), "\r\n[... %llu bytes not kept ...]\r\n", (unsigned long long)(start - pos));
                if (k > 0) send(gap, (size_t)k);
            }
            pos = start;
            if (!n) break;
            size_t m = 0;           /* line breaks as CR LF, for every terminal */
            for (size_t i = 0; i < n; i++) {
                if (in[i] == '\n') out[m++] = '\r';
                out[m++] = in[i];
            }
            send(out, m);
            pos += n;
        }
        tinyusb_cdcacm_write_flush(TINYUSB_CDC_ACM_0, 0);
    }
}

void sf_usb_serial_start(void)
{
    const tinyusb_config_cdcacm_t acm = {
        .cdc_port = TINYUSB_CDC_ACM_0,
        .callback_line_state_changed = line_state,
        .callback_line_coding_changed = line_coding,
    };
    esp_err_t e = tinyusb_cdcacm_init(&acm);
    if (e != ESP_OK) { ESP_LOGW(TAG, "USB serial unavailable (%s)", esp_err_to_name(e)); return; }
    /* Its stack and buffers in PSRAM: it never touches flash or the card, and internal RAM is
       what Wi-Fi and HTTPS run short of. (~1 KB of the stack is used.) */
    char *buf = heap_caps_malloc(CHUNK / 2 + CHUNK, MALLOC_CAP_SPIRAM);
    if (!buf || xTaskCreatePinnedToCoreWithCaps(forward, "usb_log", 3072, buf, 2, &task, 1,
                                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        free(buf);
        ESP_LOGW(TAG, "USB serial unavailable (no memory)");
        return;
    }
    sf_log_set_listener(task);
    started = true;
}

sf_usb_serial_state_t sf_usb_serial_state(void)
{
    if (!started) return SF_USB_SERIAL_OFF;
    if (!tud_mounted()) return SF_USB_SERIAL_NO_COMPUTER;
    return opened ? SF_USB_SERIAL_OPEN : SF_USB_SERIAL_READY;
}
