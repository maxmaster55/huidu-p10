#include "arabic_screen.h"

#include "huidu/hd_canvas.h"
#include "huidu/hd_font.h"
#include "huidu/hd_render.h"
#include "huidu/hd_text.h"
#include "huidu/hd_layout.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <stdio.h>
#include <string.h>

#define VW 96
#define VH 16
#define CW 32
#define TITLE "مركز التامين والامداد الفني"
#define SPEED 10
#define HOLD_MS 1800
#define HIDE_MS 120

static uint8_t s_file[4096];
static int s_ready;
static uint16_t s_file_id = 1;

static void hline(hd_canvas_t *c, int x0, int x1, int y)
{
    int x;
    for (x = x0; x <= x1; x++) hd_canvas_set(c, x, y);
}
static void vline(hd_canvas_t *c, int x, int y0, int y1)
{
    int y;
    for (y = y0; y <= y1; y++) hd_canvas_set(c, x, y);
}

static void three_frame(hd_canvas_t *c)
{
    hline(c, 1, VW - 2, 0);
    hline(c, 1, VW - 2, VH - 1);
    vline(c, 0, 1, VH - 2);
    vline(c, VW - 1, 1, VH - 2);
    vline(c, CW, 0, VH - 1);
    vline(c, 2 * CW, 0, VH - 1);
}

static void cell3(hd_canvas_t *c, int id, int live, double t, double hum)
{
    char a[12], b[12];
    int col = (id - 1) % 3;
    int x = col * CW + 3;
    snprintf(a, sizeof a, "%d", id);
    if (live && hum >= 0)
        snprintf(b, sizeof b, "%4.1f %2.0f", t, hum);
    else if (live)
        snprintf(b, sizeof b, "%4.1fC", t);
    else
        snprintf(b, sizeof b, "-- --");
    hd_text_draw(c, &hd_font_latin8, a, x, 1, HD_DIR_LTR);
    hd_text_draw(c, &hd_font_latin8, b, x, 8, HD_DIR_LTR);
}

static int upload_prog(hd_client_t *c, hd_program_t *p)
{
    int n = hd_build_program(s_file, sizeof s_file, p);
    if (n < 0) return n;
    return hd_upload_file(c, s_file_id, s_file, (size_t)n) == HD_OK ? n : HD_ERR_IO;
}

static int send_title(hd_client_t *c)
{
    hd_canvas_t cv;
    hd_program_t p;
    hd_text_style_t st;
    int tw = 0, th = 0, cols, r;
    hd_text_style_default(&st);
    st.dir = HD_DIR_RTL;
    st.x_pct = 100;
    if (hd_text_measure_ex(&hd_font_unifont16, TITLE, HD_TEXT_NUL, &st, &tw, &th) != HD_OK)
        tw = VW;
    /* Pad both sides so الفني (left in RTL) is on-canvas and can fully cross 96px. */
    cols = VW + ((tw + 16 + 7) & ~7) + VW;
    r = hd_canvas_init(&cv, s_file + HD_FILE_OVERHEAD, sizeof s_file - HD_FILE_OVERHEAD,
                       (uint16_t)cols, 32, 1);
    if (r != HD_OK) return r;
    hd_text_draw_ex(&cv, &hd_font_unifont16, TITLE, HD_TEXT_NUL, VW, 0, &st);
    memset(&p, 0, sizeof p);
    p.w = VW; p.h = VH;
    p.effect = 203;
    p.speed = SPEED;
    p.hold_s = 3;
    memcpy(p.uuid, "CENTER-TITLE0001", 16);
    p.bitmap = s_file + HD_FILE_OVERHEAD;
    p.bitmap_w = (uint16_t)cols;
    p.column_major = 1;
    p.bitmap_len = (size_t)cols * 4u;
    r = upload_prog(c, &p);
    if (r < 0) return r;
    vTaskDelay(pdMS_TO_TICKS(hd_scroll_offscreen_ms(SPEED, tw + VW) * 7 / 10));
    return r;
}

static int send_blank(hd_client_t *c)
{
    hd_canvas_t cv;
    hd_program_t p;
    int r;
    r = hd_canvas_init(&cv, s_file + HD_FILE_OVERHEAD, sizeof s_file - HD_FILE_OVERHEAD, VW, VH, 0);
    if (r != HD_OK) return r;
    memset(&p, 0, sizeof p);
    p.w = VW; p.h = VH;
    p.effect = 0;
    p.speed = SPEED;
    memcpy(p.uuid, "CENTER-BLANK0001", 16);
    p.bitmap = s_file + HD_FILE_OVERHEAD;
    p.bitmap_w = VW;
    p.bitmap_len = (size_t)cv.stride * VH;
    r = upload_prog(c, &p);
    if (r < 0) return r;
    vTaskDelay(pdMS_TO_TICKS(HIDE_MS));
    return r;
}

static int send_three(hd_client_t *c, int first, double t, double hum)
{
    hd_canvas_t cv;
    hd_program_t p;
    int r, i;
    r = hd_canvas_init(&cv, s_file + HD_FILE_OVERHEAD, sizeof s_file - HD_FILE_OVERHEAD, VW, VH, 0);
    if (r != HD_OK) return r;
    three_frame(&cv);
    for (i = 0; i < 3; i++)
        cell3(&cv, first + i, first + i == 1, t, hum);
    memset(&p, 0, sizeof p);
    p.w = VW; p.h = VH;
    p.effect = 0;
    p.speed = SPEED;
    memcpy(p.uuid, "CENTER-THREE0001", 16);
    p.bitmap = s_file + HD_FILE_OVERHEAD;
    p.bitmap_w = VW;
    p.bitmap_len = (size_t)cv.stride * VH;
    r = upload_prog(c, &p);
    if (r < 0) return r;
    vTaskDelay(pdMS_TO_TICKS(HOLD_MS));
    return r;
}

int arabic_temp_init(uint16_t w, uint16_t h)
{
    if (w != 96 || h != 16) return HD_ERR_ARG;
    s_ready = 1;
    return HD_OK;
}

uint32_t arabic_temp_pass_ms(void)
{
    return 0;
}

int arabic_temp_set(hd_client_t *c, double celsius, double humidity)
{
    int r;
    if (!s_ready || !c) return HD_ERR_ARG;
    r = send_blank(c);
    if (r < 0) return r;
    r = send_title(c);
    if (r < 0) return r;
    r = send_blank(c);
    if (r < 0) return r;
    r = send_three(c, 1, celsius, humidity);
    if (r < 0) return r;
    r = send_blank(c);
    if (r < 0) return r;
    r = send_three(c, 4, celsius, humidity);
    if (r < 0) return r;
    r = send_blank(c);
    if (r < 0) return r;
    r = send_three(c, 7, celsius, humidity);
    if (r < 0) return r;
    r = send_blank(c);
    if (r < 0) return r;
    return send_three(c, 10, celsius, humidity);
}
