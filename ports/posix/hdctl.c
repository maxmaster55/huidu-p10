/* hdctl: tiny CLI for Huidu cards over UDP. Hardware-untested. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "hd_port_posix.h"
#include "huidu/hd_client.h"
#include "huidu/hd_layout.h"

static void usage(void)
{
    fputs("usage: hdctl [-a ADDR] [-p PORT] COMMAND [ARG]\n"
          "  -a ADDR  card IP (default: broadcast 255.255.255.255)\n"
          "  -p PORT  UDP port (default 6101)\n"
          "  -s WxH   screen size in pixels (default: from discovery, else 32x16)\n"
          "commands:\n"
          "  discover            list cards on the network\n"
          "  info                show device info (first card found)\n"
          "  brightness PCT      0..100\n"
          "  on | off            screen power\n"
          "  time                sync clock to this host's local time\n"
          "  text STRING         show STRING (built-in 5x7 font; scrolls if too wide)\n"
          "  layout SPEC...      multi-area screen, SPEC = TYPE[,opt..][@X,Y,W,H]:TEXT, e.g.\n"
          "                        fixed,center:Title  scroll:a long message  live,d=1:Temp {} C=23.5\n"
          "                        TYPE fixed|scroll|live; opt center|right|left|blink|rtl|ltr|rev|d=N|w=N|zero;\n"
          "                        no @geometry = rows of equal height over the full width; live VALUE after the last '='\n"
          "  setsize             send SET_SCREEN_PARAMETER with the -s size (UNVERIFIED)\n"
          "  reboot TYPE         UNVERIFIED\n", stderr);
}

/* ---- layout command: specs from the command line ------------------------------ */
#define LAY_MAX 8
static hd_segment_t lay_seg[LAY_MAX];
static char lay_buf[LAY_MAX][64];
static char lay_head[LAY_MAX][96];
static const char *lay_val[LAY_MAX];
static uint8_t lay_work[8192];

static int parse_spec(const char *spec, int idx, int n, unsigned sw, unsigned sh)
{
    char *head = lay_head[idx], *colon, *at, *tok, *save = NULL;
    const char *text;
    unsigned x = 0, y = 0, w = sw, h = sh / (unsigned)n;
    hd_segment_t *g = &lay_seg[idx];
    colon = strchr(spec, ':');
    if (!colon || colon - spec >= (long)sizeof lay_head[0]) return -1;
    memcpy(head, spec, (size_t)(colon - spec)); head[colon - spec] = 0;
    text = colon + 1;
    y = h * (unsigned)idx;
    at = strchr(head, '@');
    if (at) { *at = 0; if (sscanf(at + 1, "%u,%u,%u,%u", &x, &y, &w, &h) != 4) return -1; }
    tok = strtok_r(head, ",", &save);
    if (!tok) return -1;
    if (!strcmp(tok, "fixed")) *g = hd_seg_fixed((uint16_t)x, (uint16_t)y, (uint16_t)w, (uint16_t)h, text);
    else if (!strcmp(tok, "scroll")) *g = hd_seg_scroll((uint16_t)x, (uint16_t)y, (uint16_t)w, (uint16_t)h, text);
    else if (!strcmp(tok, "live")) {
        const char *eq = strrchr(text, '=');
        *g = hd_seg_live((uint16_t)x, (uint16_t)y, (uint16_t)w, (uint16_t)h, text, lay_buf[idx], sizeof lay_buf[idx]);
        if (eq) { lay_val[idx] = eq + 1; ((char *)text)[eq - text] = 0; }   /* text points into argv: ours to cut */
    } else return -1;
    while ((tok = strtok_r(NULL, ",", &save))) {
        if (!strcmp(tok, "center")) g->align = HD_ALIGN_CENTER;
        else if (!strcmp(tok, "right")) g->align = HD_ALIGN_RIGHT;
        else if (!strcmp(tok, "left")) g->align = HD_ALIGN_LEFT;
        else if (!strcmp(tok, "blink")) g->blink = 1;
        else if (!strcmp(tok, "rtl")) g->dir = HD_DIR_RTL;
        else if (!strcmp(tok, "ltr")) g->dir = HD_DIR_LTR;
        else if (!strcmp(tok, "rev")) g->scroll_right = 1;
        else if (!strcmp(tok, "zero")) g->vflags |= HD_VF_ZERO;
        else if (!strncmp(tok, "d=", 2)) g->vdecimals = (uint8_t)atoi(tok + 2);
        else if (!strncmp(tok, "w=", 2)) g->vwidth = (uint8_t)atoi(tok + 2);
        else return -1;
    }
    return 0;
}

static int cmd_layout(hd_client_t *c, unsigned sw, unsigned sh, int n, char **specs)
{
    hd_layout_t l;
    int i, r;
    if (n < 1 || n > LAY_MAX) { usage(); return HD_ERR_ARG; }
    for (i = 0; i < n; i++) {
        if (parse_spec(specs[i], i, n, sw, sh) < 0) { fprintf(stderr, "hdctl: bad layout spec '%s'\n", specs[i]); return HD_ERR_ARG; }
    }
    r = hd_layout_init(&l, (uint16_t)sw, (uint16_t)sh, lay_seg, (size_t)n, lay_work, sizeof lay_work);
    if (r != HD_OK) {
        fprintf(stderr, "hdctl: layout invalid: segment %d: %s\n", l.err_seg, l.err_msg ? l.err_msg : "?");
        return r;
    }
    for (i = 0; i < n; i++) {
        char *end;
        const char *v = lay_val[i];
        double f;
        long k;
        if (!v) continue;
        k = strtol(v, &end, 10);
        if (*v && !*end) { hd_layout_set_int(&l, &lay_seg[i], k); continue; }
        f = strtod(v, &end);
        if (*v && !*end) {
            const char *dot = strchr(v, '.');
            if (dot && !lay_seg[i].vdecimals) lay_seg[i].vdecimals = (uint8_t)strlen(dot + 1);
            hd_layout_set_float(&l, &lay_seg[i], f);
        } else hd_layout_set_str(&l, &lay_seg[i], v);
    }
    r = hd_layout_push_force(&l, c);
    if (r == 1) { printf("layout: %zu bytes uploaded\n", l.last_file_len); return HD_OK; }
    return r;
}

static uint32_t local_epoch(void)
{
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    return hd_civil_to_epoch((unsigned)tm.tm_year + 1900, (unsigned)tm.tm_mon + 1, (unsigned)tm.tm_mday,
                             (unsigned)tm.tm_hour, (unsigned)tm.tm_min, (unsigned)tm.tm_sec);
}

static void print_dev(const hd_device_t *d)
{
    int i;
    printf("%u.%u.%u.%u guid=", d->ip[0], d->ip[1], d->ip[2], d->ip[3]);
    for (i = 0; i < HD_GUID_LEN; i++) printf("%02x", d->guid[i]);
    printf(" model=%u", (unsigned)hd_guid_model(d->guid));
    if (d->params.present & HD_P_SIZE) printf(" size=%ux%u", d->params.width, d->params.height);
    if (d->params.present & HD_P_FIRMWARE) printf(" fw=%s", d->params.firmware);
    if (d->params.present & HD_P_NAME) printf(" name=%s", d->params.name);
    putchar('\n');
}

int main(int argc, char **argv)
{
    const char *addr = "255.255.255.255";
    unsigned port = HD_UDP_PORT;
    int broadcast = 1, i = 1, r;
    hd_posix_t px;
    hd_transport_t t;
    hd_client_t c;
    static uint8_t tx[2048], rx[2048];
    static uint8_t work[8192];
    hd_device_t devs[8];
    unsigned sw = 0, sh = 0;
    const char *cmd, *arg;

    for (; i < argc && argv[i][0] == '-'; i++) {
        if (!strcmp(argv[i], "-a") && i + 1 < argc) { addr = argv[++i]; broadcast = 0; }
        else if (!strcmp(argv[i], "-p") && i + 1 < argc) port = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "-s") && i + 1 < argc) {
            if (sscanf(argv[++i], "%ux%u", &sw, &sh) != 2) { usage(); return 2; }
        }
        else { usage(); return 2; }
    }
    if (i >= argc) { usage(); return 2; }
    cmd = argv[i++];
    arg = i < argc ? argv[i] : NULL;

    if (hd_posix_udp_open(&px, &t, addr, (uint16_t)port, broadcast, 0) != HD_OK) {
        fputs("hdctl: cannot open socket\n", stderr);
        return 1;
    }
    hd_client_init(&c, &t, tx, sizeof tx, rx, sizeof rx, (uint32_t)time(NULL));
    c.timeout_ms = 1500; c.retries = 3;

    /* Always discover first: we need the card's GUID for every command. */
    r = !strcmp(cmd, "discover") ? hd_discover(&c, devs, 8, 2000) : hd_discover(&c, devs, 1, 1500);
    if (r < 0) { fprintf(stderr, "hdctl: discovery failed (%d)\n", r); return 1; }
    if (!strcmp(cmd, "discover")) {
        for (i = 0; i < r; i++) print_dev(&devs[i]);
        if (!r) fputs("no cards found\n", stderr);
        return r ? 0 : 1;
    }
    if (r == 0) { fputs("hdctl: no card answered\n", stderr); return 1; }
    hd_client_select(&c, &devs[0]);

    if (!strcmp(cmd, "info")) { print_dev(&devs[0]); return 0; }
    else if (!strcmp(cmd, "brightness") && arg) r = hd_set_brightness(&c, (unsigned)atoi(arg));
    else if (!strcmp(cmd, "on")) r = hd_screen_power(&c, 1);
    else if (!strcmp(cmd, "off")) r = hd_screen_power(&c, 0);
    else if (!strcmp(cmd, "time")) r = hd_set_time(&c, local_epoch());
    else if (!strcmp(cmd, "text") && arg) {
        hd_text_opts_t o;
        if (!sw) { sw = devs[0].params.width; sh = devs[0].params.height; }
        if (!sw) { sw = 32; sh = 16; }
        hd_text_opts_default(&o, (uint16_t)sw, (uint16_t)sh);
        o.file_id = (uint16_t)time(NULL);
        r = hd_send_text(&c, &o, arg, work, sizeof work);
    }
    else if (!strcmp(cmd, "layout") && arg) {
        if (!sw) { sw = devs[0].params.width; sh = devs[0].params.height; }
        if (!sw) { sw = 32; sh = 16; }
        r = cmd_layout(&c, sw, sh, argc - i, argv + i);
    }
    else if (!strcmp(cmd, "setsize")) r = hd_set_screen_size(&c, (uint16_t)(sw ? sw : 32), (uint16_t)(sh ? sh : 16), 100);
    else if (!strcmp(cmd, "reboot") && arg) r = hd_reboot(&c, (uint8_t)atoi(arg));
    else { usage(); return 2; }
    if (r != HD_OK) { fprintf(stderr, "hdctl: %s failed (%d, status %u)\n", cmd, r, c.last_status); return 1; }
    puts("ok");
    hd_posix_close(&px);
    return 0;
}
