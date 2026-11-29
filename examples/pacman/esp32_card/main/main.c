/* Auto-playing Pac-Man streamed to a Huidu HD-W2 card over Wi-Fi/UDP 6101.
 * Wi-Fi credentials are NOT in the firmware: they are entered on the serial console
 * (115200) and kept in NVS. Console commands (one per line):
 *   scan                       NET <idx> <rssi> <ssid>   (HD-* first)
 *   wifi                       clear NVS and run the interactive setup
 *   wifi set <ssid> <password> join + save; prints WIFI OK <ip> | WIFI FAIL <reason>  (quotes ok)
 *   wifi clear                 forget the network
 *   status                     STATUS wifi=<ok|down> ssid=<..> card=<ip|none> fps=<..>
 * The password is never printed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "huidu/hd_client.h"
#include "hd_port_esp.h"
#include "pacman.h"

static const char *TAG = "pacman";

/* ---- shared state ---------------------------------------------------------- */
#define B_GOT_IP 1
#define B_FAIL 2
static EventGroupHandle_t s_ev;
static SemaphoreHandle_t s_lock;
static volatile int s_joining, s_want, s_up, s_quiet;
static volatile int s_reason;
static char s_ssid[33], s_ip[16] = "none", s_card[16] = "none";
static volatile float s_fps;

/* ---- NVS -------------------------------------------------------------------- */
static int cred_load(char *ssid, size_t sn, char *pass, size_t pn)
{
    nvs_handle_t h; int ok = 0;
    if (nvs_open("wifi", NVS_READONLY, &h) != ESP_OK) return 0;
    if (nvs_get_str(h, "ssid", ssid, &sn) == ESP_OK) {
        ok = 1;
        if (nvs_get_str(h, "pass", pass, &pn) != ESP_OK) pass[0] = 0;
    }
    nvs_close(h);
    return ok;
}
static void cred_save(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, "ssid", ssid); nvs_set_str(h, "pass", pass); nvs_commit(h); nvs_close(h);
}
static void cred_clear(void)
{
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READWRITE, &h) == ESP_OK) { nvs_erase_all(h); nvs_commit(h); nvs_close(h); }
}

/* ---- Wi-Fi ------------------------------------------------------------------ */
static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *d = data;
        s_up = 0; strcpy(s_ip, "none"); s_reason = d->reason;
        if (s_joining) xEventGroupSetBits(s_ev, B_FAIL);
        else if (s_want) esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = data;
        snprintf(s_ip, sizeof s_ip, "%d.%d.%d.%d", IP2STR(&e->ip_info.ip));
        s_up = 1;
        xEventGroupSetBits(s_ev, B_GOT_IP);
    }
}

static const char *reason_str(int r, char *buf, size_t n)
{
    if (r == WIFI_REASON_NO_AP_FOUND) return "no_ap";
    if (r == WIFI_REASON_AUTH_FAIL || r == WIFI_REASON_HANDSHAKE_TIMEOUT || r == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
        r == WIFI_REASON_AUTH_EXPIRE || r == WIFI_REASON_MIC_FAILURE) return "auth";
    if (r == 0) return "timeout";
    snprintf(buf, n, "reason%d", r);
    return buf;
}

/* Returns 0 on success (s_ip valid), else <0 and *why set. */
static int wifi_join(const char *ssid, const char *pass, const char **why)
{
    static char rb[16];
    wifi_config_t wc = {0};
    EventBits_t bits;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_joining = 1; s_want = 0; s_reason = 0;
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(150));
    xEventGroupClearBits(s_ev, B_GOT_IP | B_FAIL);
    strlcpy((char *)wc.sta.ssid, ssid, sizeof wc.sta.ssid);
    strlcpy((char *)wc.sta.password, pass, sizeof wc.sta.password);
    wc.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    esp_wifi_set_config(WIFI_IF_STA, &wc);
    esp_wifi_connect();
    bits = xEventGroupWaitBits(s_ev, B_GOT_IP | B_FAIL, pdFALSE, pdFALSE, pdMS_TO_TICKS(15000));
    s_joining = 0;
    if (bits & B_GOT_IP) {
        strlcpy(s_ssid, ssid, sizeof s_ssid);
        s_want = 1;
        xSemaphoreGive(s_lock);
        return 0;
    }
    esp_wifi_disconnect();
    *why = (bits & B_FAIL) ? reason_str(s_reason, rb, sizeof rb) : "timeout";
    xSemaphoreGive(s_lock);
    return -1;
}

typedef struct { char ssid[33]; int8_t rssi; } net_t;
static net_t s_nets[24];
static int s_nn;

static int is_pref(const char *s)
{
    size_t n = strlen(CONFIG_PM_SSID_PREFIX);
    if (n && strncmp(s, CONFIG_PM_SSID_PREFIX, n) == 0) return 1;
    return strncmp(s, "HD-", 3) == 0 || strncmp(s, "W2_", 3) == 0;
}

static void do_scan(void)
{
    static wifi_ap_record_t rec[24];
    uint16_t n = 24; int i, j, pass;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_nn = 0;
    wifi_scan_config_t sc = {0};
    if (esp_wifi_scan_start(&sc, true) == ESP_OK && esp_wifi_scan_get_ap_records(&n, rec) == ESP_OK) {
        for (pass = 1; pass >= 0; pass--)       /* HD-* first, each group by RSSI (driver order) */
            for (i = 0; i < n; i++) {
                const char *s = (const char *)rec[i].ssid;
                int dup = 0;
                if (!s[0] || is_pref(s) != pass) continue;
                for (j = 0; j < s_nn; j++) if (!strcmp(s_nets[j].ssid, s)) dup = 1;
                if (dup || s_nn >= 24) continue;
                strlcpy(s_nets[s_nn].ssid, s, 33); s_nets[s_nn].rssi = rec[i].rssi; s_nn++;
            }
    }
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "scan: %d networks", s_nn);
    for (i = 0; i < s_nn; i++) ESP_LOGI(TAG, "scan[%d] %d dBm '%s'", i + 1, s_nets[i].rssi, s_nets[i].ssid);
}

/* ---- console line editor ---------------------------------------------------- */
enum { ECHO_ON, ECHO_MASK, ECHO_AUTO };
static void out(const char *s) { fputs(s, stdout); fflush(stdout); }

static void read_line(char *buf, size_t cap, int mode)
{
    size_t n = 0; uint8_t c; static int last_cr;
    for (;;) {
        if (uart_read_bytes(UART_NUM_0, &c, 1, portMAX_DELAY) != 1) continue;
        if (c == '\n' && last_cr) { last_cr = 0; continue; }
        last_cr = (c == '\r');
        if (c == '\r' || c == '\n') { buf[n] = 0; out("\r\n"); return; }
        if (c == 8 || c == 127) { if (n) { n--; out("\b \b"); } continue; }
        if (c == 21) { while (n) { n--; out("\b \b"); } continue; }
        if (c < 32 || n + 1 >= cap) continue;
        buf[n++] = (char)c; buf[n] = 0;
        if (mode == ECHO_ON) { char e[2] = {(char)c, 0}; out(e); }
        else if (mode == ECHO_MASK || strncmp(buf, "wifi set ", 9) == 0) out("*");
        else { char e[2] = {(char)c, 0}; out(e); }
    }
}

static int tokenize(char *s, char **argv, int max)
{
    int n = 0;
    while (*s && n < max) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (*s == '"') { argv[n++] = ++s; while (*s && *s != '"') s++; }
        else { argv[n++] = s; while (*s && *s != ' ') s++; }
        if (*s) *s++ = 0;
    }
    return n;
}

static void print_status(void)
{
    printf("STATUS wifi=%s ssid=%s card=%s fps=%.1f\r\n", s_up ? "ok" : "down", s_ssid, s_card, (double)s_fps);
}

static void print_scan(void)
{
    int i;
    do_scan();
    for (i = 0; i < s_nn; i++) printf("NET %d %d %s\r\n", i + 1, s_nets[i].rssi, s_nets[i].ssid);
    printf("SCAN DONE %d\r\n", s_nn);
}

static void setup_interactive(void);

/* Handle one command line; returns 1 if it was a command. line is modified. */
static int run_command(char *line)
{
    char *a[6]; int n;
    char tmp[128];
    strlcpy(tmp, line, sizeof tmp);
    n = tokenize(tmp, a, 6);
    if (!n) return 0;
    if (!strcmp(a[0], "scan") && n == 1) { print_scan(); return 1; }
    if (!strcmp(a[0], "status") && n == 1) { print_status(); return 1; }
    if (!strcmp(a[0], "wifi") && n == 2 && !strcmp(a[1], "clear")) {
        s_want = 0; cred_clear(); esp_wifi_disconnect(); s_ssid[0] = 0;
        printf("WIFI CLEARED\r\n"); return 1;
    }
    if (!strcmp(a[0], "wifi") && n >= 3 && !strcmp(a[1], "set")) {
        const char *why = "";
        const char *pass = n >= 4 ? a[3] : "";
        printf("WIFI JOINING %s\r\n", a[2]);
        if (wifi_join(a[2], pass, &why) == 0) { cred_save(a[2], pass); printf("WIFI OK %s\r\n", s_ip); }
        else printf("WIFI FAIL %s\r\n", why);
        return 1;
    }
    if (!strcmp(a[0], "wifi") && n == 1) { cred_clear(); s_want = 0; esp_wifi_disconnect(); setup_interactive(); return 1; }
    return 0;
}

static void setup_interactive(void)
{
    char line[128], pass[65];
    int i, sel;
    while (!s_up) {
        do_scan();
        out("\r\nWi-Fi setup. Networks (HD-* first):\r\n");
        for (i = 0; i < s_nn; i++) printf("  %d) %-24s %d dBm\r\n", i + 1, s_nets[i].ssid, s_nets[i].rssi);
        if (!s_nn) out("  (none found; type a name, or 'scan' to retry)\r\n");
        printf("Choose network [1] (number or name): "); fflush(stdout);
        read_line(line, sizeof line, ECHO_AUTO);
        if (run_command(line)) { if (s_up) return; continue; }
        if (!line[0]) { if (!s_nn) continue; sel = 0; }
        else if (isdigit((unsigned char)line[0]) && atoi(line) >= 1 && atoi(line) <= s_nn) sel = atoi(line) - 1;
        else { sel = -1; }
        char ssid[33];
        strlcpy(ssid, sel >= 0 ? s_nets[sel].ssid : line, sizeof ssid);
        out("Password [Enter = default]: ");
        read_line(pass, sizeof pass, ECHO_MASK);
        if (!pass[0]) {
            if (CONFIG_PM_DEFAULT_PASSWORD_HINT[0]) strlcpy(pass, CONFIG_PM_DEFAULT_PASSWORD_HINT, sizeof pass);
            else { pass[0] = '0'; memset(pass + 1, '8', 8); pass[9] = 0; }
        }
        printf("Joining '%s' ...\r\n", ssid);
        {
            const char *why = "";
            if (wifi_join(ssid, pass, &why) == 0) { cred_save(ssid, pass); printf("OK joined '%s', IP %s (saved)\r\n", ssid, s_ip); }
            else printf("FAIL (%s)\r\n", why);
        }
    }
}

static void console_task(void *arg)
{
    char line[160];
    (void)arg;
    for (;;) { read_line(line, sizeof line, ECHO_AUTO); if (line[0] && !run_command(line)) out("commands: scan | wifi | wifi set <ssid> <pass> | wifi clear | status\r\n"); }
}

static void button_task(void *arg)
{
    int held = 0;
    (void)arg;
    gpio_set_direction(GPIO_NUM_0, GPIO_MODE_INPUT);
    gpio_set_pull_mode(GPIO_NUM_0, GPIO_PULLUP_ONLY);
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
        held = gpio_get_level(GPIO_NUM_0) == 0 ? held + 1 : 0;
        if (held >= 30) { cred_clear(); ESP_LOGW(TAG, "BOOT held 3 s: Wi-Fi credentials cleared, restarting"); vTaskDelay(pdMS_TO_TICKS(200)); esp_restart(); }
    }
}

/* ---- counting transport wrapper --------------------------------------------- */
typedef struct { hd_transport_t in; unsigned long tx_b, rx_b; } counted_t;
static int c_send(void *x, const uint8_t *b, size_t n) { counted_t *c = x; int r = c->in.send(c->in.ctx, b, n); if (r > 0) c->tx_b += (unsigned long)r; return r; }
static int c_recv(void *x, uint8_t *b, size_t cap, uint32_t ms, uint8_t ip[4]) { counted_t *c = x; int r = c->in.recv(c->in.ctx, b, cap, ms, ip); if (r > 0) c->rx_b += (unsigned long)r; return r; }
static int c_peer(void *x, const uint8_t ip[4]) { counted_t *c = x; return c->in.set_peer ? c->in.set_peer(c->in.ctx, ip) : 0; }
static uint32_t c_now(void *x) { counted_t *c = x; return c->in.now_ms(c->in.ctx); }
static void c_sleep(void *x, uint32_t ms) { counted_t *c = x; if (c->in.sleep_ms) c->in.sleep_ms(c->in.ctx, ms); }

/* ---- game streaming ---------------------------------------------------------- */
static void stream_once(void)
{
    static uint8_t tx[HD_MIN_TX_BUF + 64], rx[HD_MIN_RX_BUF + 64], work[HD_FILE_OVERHEAD + PM_FB_BYTES + 64];
    static pacman_t g;
    hd_esp_t port; counted_t ct; hd_transport_t t; hd_client_t c; hd_device_t dev;
    int r, tries, fails = 0;
    unsigned w, h, n = 0;
    int64_t t0, tl, tf;

    if (hd_esp_udp_open(&port, &ct.in, "255.255.255.255", HD_UDP_PORT, 1) != HD_OK) { ESP_LOGE(TAG, "udp open failed"); vTaskDelay(pdMS_TO_TICKS(2000)); return; }
    t.ctx = &ct; t.send = c_send; t.recv = c_recv; t.set_peer = c_peer; t.now_ms = c_now; t.sleep_ms = c_sleep;
    hd_client_init(&c, &t, tx, sizeof tx, rx, sizeof rx, esp_random());
    c.timeout_ms = 1500; c.retries = 3;
    for (tries = 1, r = 0; s_up; tries++) {
        r = hd_discover(&c, &dev, 1, 3000);
        if (r == 1) break;
        ESP_LOGW(TAG, "discover try %d: no card answered (%d)", tries, r);
        if (tries >= 20) break;
    }
    if (r != 1) { hd_esp_close(&port); vTaskDelay(pdMS_TO_TICKS(3000)); return; }
    snprintf(s_card, sizeof s_card, "%u.%u.%u.%u", dev.ip[0], dev.ip[1], dev.ip[2], dev.ip[3]);
    ESP_LOGI(TAG, "CARD %s model-id %u size %ux%u firmware '%s' guid-model %u", s_card, (unsigned)dev.params.model,
             dev.params.width, dev.params.height, dev.params.firmware, hd_guid_model(dev.guid));
    hd_client_select(&c, &dev);
    w = dev.params.width; h = dev.params.height;
    if (pm_init(&g, w, h, esp_random())) { w = CONFIG_PM_FALLBACK_W; h = CONFIG_PM_FALLBACK_H; if (pm_init(&g, w, h, esp_random())) { w = 32; h = 16; pm_init(&g, w, h, esp_random()); } }
    ESP_LOGI(TAG, "streaming %ux%u auto-play, cap %d fps", w, h, CONFIG_PM_MAX_FPS);
    ct.tx_b = ct.rx_b = 0;
    t0 = tl = tf = esp_timer_get_time();
    while (s_up && fails < 8) {
        hd_program_t p;
        pm_tick(&g, pm_ai_input(&g));
        memset(&p, 0, sizeof p);
        memcpy(work + HD_FILE_OVERHEAD, g.fb, (size_t)g.stride * g.h);
        p.w = g.w; p.h = g.h; p.effect = HD_FX_STATIC; p.speed = 10; p.hold_s = 3;
        memcpy(p.uuid, "PACMAN-GAME-0001", 16);
        p.bitmap = work + HD_FILE_OVERHEAD; p.bitmap_len = (size_t)g.stride * g.h; p.bitmap_w = g.w;
        r = hd_build_program(work, sizeof work, &p);
        if (r > 0) r = hd_upload_file(&c, 0x5043, work, (size_t)r);
        if (r != HD_OK) { fails++; ESP_LOGW(TAG, "frame upload failed (%d, status %u) [%d/8]", r, c.last_status, fails); }
        else { fails = 0; n++; }
        {
            int64_t now = esp_timer_get_time();
            if (now - tl >= 5000000) {
                s_fps = (float)n * 1e6f / (float)(now - t0);
                ESP_LOGI(TAG, "STREAM frames=%u fps=%.2f tx=%lu B/frame rx=%lu B/frame score=%u level=%u lives=%u",
                         n, (double)s_fps, n ? ct.tx_b / n : 0, n ? ct.rx_b / n : 0, (unsigned)g.score, g.level, g.lives);
                tl = now;
            }
            if (CONFIG_PM_MAX_FPS > 0) {
                int64_t due = tf + 1000000 / CONFIG_PM_MAX_FPS;
                if (now < due) vTaskDelay(pdMS_TO_TICKS((due - now) / 1000) + 1);
                tf = esp_timer_get_time();
                if (tf - due > 1000000) tf = due;
            }
        }
    }
    ESP_LOGW(TAG, "stream ended (wifi %s, fails %d): rediscovering", s_up ? "up" : "down", fails);
    strcpy(s_card, "none"); s_fps = 0;
    hd_esp_close(&port);
}

void app_main(void)
{
    char ssid[33] = "", pass[65] = "";
    int i;
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) { nvs_flash_erase(); nvs_flash_init(); }
    uart_driver_install(UART_NUM_0, 512, 0, 0, NULL, 0);
    s_ev = xEventGroupCreate(); s_lock = xSemaphoreCreateMutex();
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg);
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_start();
    gpio_set_direction(GPIO_NUM_0, GPIO_MODE_INPUT);
    gpio_set_pull_mode(GPIO_NUM_0, GPIO_PULLUP_ONLY);
    xTaskCreate(button_task, "btn", 2048, NULL, 3, NULL);
    ESP_LOGI(TAG, "Pac-Man card streamer. Serial commands: scan | wifi | wifi set <ssid> <pass> | wifi clear | status");

    /* GPIO0 held 3 s after the app starts (not during reset: that is download mode) re-runs setup. */
    {
        int held = 0;
        for (i = 0; i < 30; i++) {
            if (gpio_get_level(GPIO_NUM_0) != 0) { held = 0; break; }
            held++;
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        if (held >= 30) {
            ESP_LOGW(TAG, "BOOT held 3 s at start: skipping saved Wi-Fi, running setup");
            cred_clear();
            ssid[0] = pass[0] = 0;
        }
    }

    if (ssid[0] == 0 && cred_load(ssid, sizeof ssid, pass, sizeof pass)) {
        for (i = 1; i <= 3 && !s_up; i++) {
            const char *why = "";
            ESP_LOGI(TAG, "joining saved network '%s' (attempt %d/3)", ssid, i);
            if (wifi_join(ssid, pass, &why) != 0) ESP_LOGW(TAG, "join failed: %s", why);
        }
    } else ESP_LOGI(TAG, "no saved Wi-Fi");
    if (!s_up) setup_interactive();
    ESP_LOGI(TAG, "joined '%s' ip %s", s_ssid, s_ip);
    xTaskCreate(console_task, "console", 4096, NULL, 4, NULL);
    for (;;) {
        if (!s_up) { vTaskDelay(pdMS_TO_TICKS(1000)); continue; }
        stream_once();
    }
}
