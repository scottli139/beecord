// 宿主仿真显示实现（sim_display.c）。
#include "sim_display.h"

#include <stdio.h>
#include <string.h>

#include "desk_metrics.h"

#define FB_W DESK_SCREEN_W
#define FB_H DESK_SCREEN_H
#define CHUNK_LINES 40 // 与板级 BOARD_DISPLAY_BUFFER_LINES 一致的分块刷新

static lv_display_t *s_disp;
static uint16_t s_fb[FB_W * FB_H];
static uint16_t s_chunk[FB_W * CHUNK_LINES];
static lv_indev_t *s_kbd_indev;

// ---------- 无头帧缓冲 ----------

static void headless_flush(lv_display_t *disp, const lv_area_t *area,
                           uint8_t *px_map)
{
    (void)disp;
    const int32_t w = area->x2 - area->x1 + 1;
    const int32_t h = area->y2 - area->y1 + 1;
    const uint16_t *src = (const uint16_t *)px_map;
    for (int32_t y = 0; y < h; y++) {
        uint16_t *dst = &s_fb[(area->y1 + y) * FB_W + area->x1];
        memcpy(dst, src + y * w, (size_t)w * 2u);
    }
    lv_display_flush_ready(disp);
}

lv_display_t *sim_display_create_headless(void)
{
    memset(s_fb, 0, sizeof(s_fb));
    s_disp = lv_display_create(FB_W, FB_H);
    lv_display_set_color_format(s_disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(s_disp, s_chunk, NULL, sizeof(s_chunk),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(s_disp, headless_flush);
    return s_disp;
}

const uint16_t *sim_display_framebuffer(void)
{
    return s_fb;
}

// ---------- SDL 窗口 ----------

lv_display_t *sim_display_create_sdl(void)
{
    s_disp = lv_sdl_window_create(FB_W, FB_H);
    if (s_disp == NULL) {
        return NULL;
    }
    lv_sdl_window_set_resizeable(s_disp, false);
    lv_indev_t *mouse = lv_sdl_mouse_create();
    (void)mouse;
    s_kbd_indev = lv_sdl_keyboard_create();
    return s_disp;
}

lv_display_t *sim_display_get(void)
{
    return s_disp;
}

lv_indev_t *sim_display_keyboard_indev(void)
{
    return s_kbd_indev;
}

// ---------- BMP 导出（RGB565 → 24 位 BMP，与 ui_snapshot.c 同一换算） ----------

static void wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

int sim_display_dump_bmp(const char *path)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        fprintf(stderr, "dump: open %s failed\n", path);
        return -1;
    }
    const uint32_t row_raw = FB_W * 3u;
    const uint32_t pad = (4u - (row_raw & 3u)) & 3u;
    const uint32_t row_out = row_raw + pad;
    const uint32_t image_size = row_out * FB_H;

    uint8_t header[54];
    memset(header, 0, sizeof(header));
    header[0] = 'B';
    header[1] = 'M';
    wr32(header + 2, 54u + image_size);
    wr32(header + 10, 54u);
    wr32(header + 14, 40u);
    wr32(header + 18, FB_W);
    wr32(header + 22, FB_H);
    wr16(header + 26, 1u);
    wr16(header + 28, 24u);
    wr32(header + 34, image_size);
    fwrite(header, 1, sizeof(header), file);

    static uint8_t row[FB_W * 3u + 4u];
    for (int32_t y = FB_H - 1; y >= 0; y--) {
        const uint16_t *src = &s_fb[y * FB_W];
        for (uint32_t x = 0; x < FB_W; x++) {
            const uint16_t v = src[x];
            row[x * 3u + 0u] = (uint8_t)((v & 0x1Fu) << 3 | (v & 0x1Fu) >> 2);
            row[x * 3u + 1u] = (uint8_t)(((v >> 5) & 0x3Fu) << 2 | ((v >> 5) & 0x3Fu) >> 4);
            row[x * 3u + 2u] = (uint8_t)((v >> 11) << 3 | (v >> 11) >> 2);
        }
        memset(row + row_raw, 0, pad);
        fwrite(row, 1, row_out, file);
    }
    fclose(file);
    return 0;
}
