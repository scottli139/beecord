// Beecord 2.16 桌面图标实现（desk_icons.c）。
// 光栅化：24×24 视图盒路径 → 4× 超采样覆盖率 → 盒式滤波降到目标尺寸，
// 输出 ARGB8888 canvas（透明底 + 着色描边／填充）。描边宽度随尺寸等比（2px@24）。
#include "desk_icons.h"

#include "src/widgets/canvas/lv_canvas_private.h"

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define ICON_VIEWBOX 24.0f
#define ICON_SUPERSAMPLE 4

typedef struct {
    float x;
    float y;
} pt_t;

// 折线（圆头圆接）：点列 + 点数
typedef struct {
    const pt_t *pts;
    uint8_t count;
} polyline_t;

// 圆弧：圆心/半径/起止角（度，屏幕坐标 y 向下，0°=+x，顺时针为正）
typedef struct {
    float cx;
    float cy;
    float r;
    float start_deg;
    float end_deg;
} arc_t;

typedef struct {
    const polyline_t *lines;
    uint8_t line_count;
    const arc_t *arcs;
    uint8_t arc_count;
    const pt_t *fill;
    uint8_t fill_count;
    bool close_capsule; // 麦克风拾音头：圆角矩形描边
} icon_path_t;

// ---------- 路径定义（取自 prototype/desktop-2.16.html 的 SVG symbol） ----------

// 麦克风：rect x8 y3 w8 h13 rx4；M5 11a7 7 0 0 0 14 0；M12 18v3；M8 21h8
static const pt_t s_mic_stem[] = { { 12, 18 }, { 12, 21 } };
static const pt_t s_mic_base[] = { { 8, 21 }, { 16, 21 } };
static const polyline_t s_mic_lines[] = {
    { s_mic_stem, 2 },
    { s_mic_base, 2 },
};
static const arc_t s_mic_arcs[] = {
    { 12, 11, 7, 0, 180 }, // 下半圆（y 向下：0°→180° 经 90° 为下半）
};
static const icon_path_t s_mic_path = {
    .lines = s_mic_lines,
    .line_count = 2,
    .arcs = s_mic_arcs,
    .arc_count = 1,
    .close_capsule = true,
};

// 标记旗：M6 21V4；M6 5h11l-3 4 3 4H6
static const pt_t s_flag_pole[] = { { 6, 21 }, { 6, 4 } };
static const pt_t s_flag_cloth[] = { { 6, 5 }, { 17, 5 }, { 14, 9 }, { 17, 13 }, { 6, 13 } };
static const polyline_t s_flag_lines[] = {
    { s_flag_pole, 2 },
    { s_flag_cloth, 5 },
};
static const icon_path_t s_flag_path = {
    .lines = s_flag_lines,
    .line_count = 2,
    .arcs = NULL,
    .arc_count = 0,
    .close_capsule = false,
};

// 电源：M12 2v10；M6.3 5.8a8 8 0 1 0 11.4 0（顶部留口的圆）
static const pt_t s_power_stem[] = { { 12, 2 }, { 12, 12 } };
static const polyline_t s_power_lines[] = {
    { s_power_stem, 2 },
};
static const arc_t s_power_arcs[] = {
    // 缺口在顶部：从 227.4° 经 180°/90°/0° 到 312.6°（y 向下坐标系）
    { 12, 12, 8, 227.4f, 312.6f + 360.0f },
};
static const icon_path_t s_power_path = {
    .lines = s_power_lines,
    .line_count = 1,
    .arcs = s_power_arcs,
    .arc_count = 1,
    .close_capsule = false,
};

// 告警：M12 3 2.8 20h18.4Z；M12 9v5；M12 17h.01
static const pt_t s_alert_triangle[] = { { 12, 3 }, { 2.8f, 20 }, { 21.2f, 20 }, { 12, 3 } };
static const pt_t s_alert_stem[] = { { 12, 9 }, { 12, 14 } };
static const pt_t s_alert_dot[] = { { 12, 17 }, { 12, 17.01f } };
static const polyline_t s_alert_lines[] = {
    { s_alert_triangle, 4 },
    { s_alert_stem, 2 },
    { s_alert_dot, 2 },
};
static const icon_path_t s_alert_path = {
    .lines = s_alert_lines,
    .line_count = 3,
    .arcs = NULL,
    .arc_count = 0,
    .close_capsule = false,
};

// 充电：M13 2 4 14h7l-1 8 9-12h-7Z
static const pt_t s_charge_fill[] = {
    { 13, 2 }, { 4, 14 }, { 11, 14 }, { 10, 22 }, { 19, 10 }, { 12, 10 },
};
static const icon_path_t s_charge_path = {
    .fill = s_charge_fill,
    .fill_count = 6,
};

// 药丸：旋转 -45° 胶囊轮廓 + 中线（原型 i-pill）
static const pt_t s_pill_side1[] = { { 11.2929f, 18.3640f }, { 18.3640f, 11.2929f } };
static const pt_t s_pill_side2[] = { { 12.7071f, 5.6360f }, { 5.6360f, 12.7071f } };
static const pt_t s_pill_mid[] = { { 8.4645f, 15.5355f }, { 15.5355f, 8.4645f } };
static const polyline_t s_pill_lines[] = {
    { s_pill_side1, 2 },
    { s_pill_side2, 2 },
    { s_pill_mid, 2 },
};
static const arc_t s_pill_arcs[] = {
    { 8.4645f, 15.5355f, 4.0f, 45.0f, 225.0f },
    { 15.5355f, 8.4645f, 4.0f, 225.0f, 405.0f },
};
static const icon_path_t s_pill_path = {
    .lines = s_pill_lines,
    .line_count = 3,
    .arcs = s_pill_arcs,
    .arc_count = 2,
    .close_capsule = false,
};

// 四宫格：四个 7×7 圆角方框（原型 i-widgets）
static const pt_t s_grid_a[] = { { 3, 3 }, { 10, 3 }, { 10, 10 }, { 3, 10 }, { 3, 3 } };
static const pt_t s_grid_b[] = { { 14, 3 }, { 21, 3 }, { 21, 10 }, { 14, 10 }, { 14, 3 } };
static const pt_t s_grid_c[] = { { 3, 14 }, { 10, 14 }, { 10, 21 }, { 3, 21 }, { 3, 14 } };
static const pt_t s_grid_d[] = { { 14, 14 }, { 21, 14 }, { 21, 21 }, { 14, 21 }, { 14, 14 } };
static const polyline_t s_grid_lines[] = {
    { s_grid_a, 5 }, { s_grid_b, 5 }, { s_grid_c, 5 }, { s_grid_d, 5 },
};
static const icon_path_t s_grid_path = {
    .lines = s_grid_lines,
    .line_count = 4,
    .arcs = NULL,
    .arc_count = 0,
    .close_capsule = false,
};

// 底部导航统一线框图标（全部 24×24 / 2px 描边，取自原型 SVG symbol）
static const pt_t s_nav_home_roof[] = { { 3, 11.5f }, { 12, 4 }, { 21, 11.5f } };
static const pt_t s_nav_home_walls[] = { { 5.5f, 10 }, { 5.5f, 20 }, { 18.5f, 20 }, { 18.5f, 10 } };
static const pt_t s_nav_home_door[] = { { 9.5f, 20 }, { 9.5f, 14 }, { 14.5f, 14 }, { 14.5f, 20 } };
static const polyline_t s_nav_home_lines[] = {
    { s_nav_home_roof, 3 }, { s_nav_home_walls, 4 }, { s_nav_home_door, 4 },
};
static const icon_path_t s_nav_home_path = {
    .lines = s_nav_home_lines, .line_count = 3, .arcs = NULL, .arc_count = 0,
};

static const pt_t s_nav_list_l1[] = { { 9, 6 }, { 20, 6 } };
static const pt_t s_nav_list_l2[] = { { 9, 12 }, { 20, 12 } };
static const pt_t s_nav_list_l3[] = { { 9, 18 }, { 20, 18 } };
static const pt_t s_nav_list_d1[] = { { 4, 6 }, { 4.05f, 6 } };
static const pt_t s_nav_list_d2[] = { { 4, 12 }, { 4.05f, 12 } };
static const pt_t s_nav_list_d3[] = { { 4, 18 }, { 4.05f, 18 } };
static const polyline_t s_nav_list_lines[] = {
    { s_nav_list_l1, 2 }, { s_nav_list_l2, 2 }, { s_nav_list_l3, 2 },
    { s_nav_list_d1, 2 }, { s_nav_list_d2, 2 }, { s_nav_list_d3, 2 },
};
static const icon_path_t s_nav_list_path = {
    .lines = s_nav_list_lines, .line_count = 6, .arcs = NULL, .arc_count = 0,
};

static const pt_t s_nav_sync_top[] = { { 8, 7 }, { 19, 7 }, { 16, 4 } };
static const pt_t s_nav_sync_top2[] = { { 19, 7 }, { 16, 10 } };
static const pt_t s_nav_sync_bottom[] = { { 16, 17 }, { 5, 17 }, { 8, 20 } };
static const pt_t s_nav_sync_bottom2[] = { { 5, 17 }, { 8, 14 } };
static const polyline_t s_nav_sync_lines[] = {
    { s_nav_sync_top, 3 }, { s_nav_sync_top2, 2 },
    { s_nav_sync_bottom, 3 }, { s_nav_sync_bottom2, 2 },
};
static const icon_path_t s_nav_sync_path = {
    .lines = s_nav_sync_lines, .line_count = 4, .arcs = NULL, .arc_count = 0,
};

static const pt_t s_nav_gear_t0[] = { { 17.2f, 12 }, { 19.0f, 12 } };
static const pt_t s_nav_gear_t1[] = { { 15.68f, 8.32f }, { 16.95f, 7.05f } };
static const pt_t s_nav_gear_t2[] = { { 12, 6.8f }, { 12, 5.0f } };
static const pt_t s_nav_gear_t3[] = { { 8.32f, 8.32f }, { 7.05f, 7.05f } };
static const pt_t s_nav_gear_t4[] = { { 6.8f, 12 }, { 5.0f, 12 } };
static const pt_t s_nav_gear_t5[] = { { 8.32f, 15.68f }, { 7.05f, 16.95f } };
static const pt_t s_nav_gear_t6[] = { { 12, 17.2f }, { 12, 19.0f } };
static const pt_t s_nav_gear_t7[] = { { 15.68f, 15.68f }, { 16.95f, 16.95f } };
static const polyline_t s_nav_gear_lines[] = {
    { s_nav_gear_t0, 2 }, { s_nav_gear_t1, 2 }, { s_nav_gear_t2, 2 }, { s_nav_gear_t3, 2 },
    { s_nav_gear_t4, 2 }, { s_nav_gear_t5, 2 }, { s_nav_gear_t6, 2 }, { s_nav_gear_t7, 2 },
};
static const arc_t s_nav_gear_arcs[] = {
    { 12, 12, 5.2f, 0, 360 },
    { 12, 12, 2.0f, 0, 360 },
};
static const icon_path_t s_nav_gear_path = {
    .lines = s_nav_gear_lines, .line_count = 8,
    .arcs = s_nav_gear_arcs, .arc_count = 2,
};

// ---------- 光栅化 ----------

typedef struct {
    uint8_t *cov; // (size*SS)^2 覆盖率 0..255
    int32_t dim;  // size*SS
    float scale;  // 视图盒 → 超采样坐标
    float stroke; // 描边半径（超采样像素）
} raster_t;

static void stamp(raster_t *r, float cx, float cy)
{
    const float rad = r->stroke;
    const int32_t x0 = (int32_t)floorf(cx - rad);
    const int32_t x1 = (int32_t)ceilf(cx + rad);
    const int32_t y0 = (int32_t)floorf(cy - rad);
    const int32_t y1 = (int32_t)ceilf(cy + rad);
    for (int32_t y = y0; y <= y1; y++) {
        if (y < 0 || y >= r->dim) {
            continue;
        }
        for (int32_t x = x0; x <= x1; x++) {
            if (x < 0 || x >= r->dim) {
                continue;
            }
            const float dx = (float)x + 0.5f - cx;
            const float dy = (float)y + 0.5f - cy;
            if (dx * dx + dy * dy <= rad * rad) {
                r->cov[y * r->dim + x] = 255u;
            }
        }
    }
}

static void draw_segment(raster_t *r, pt_t a, pt_t b)
{
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float len = sqrtf(dx * dx + dy * dy);
    const float step = 0.5f; // 超采样像素步长，保证连续
    const int32_t n = (int32_t)(len / step) + 1;
    for (int32_t i = 0; i <= n; i++) {
        const float t = (float)i / (float)n;
        stamp(r, a.x + dx * t, a.y + dy * t);
    }
}

static pt_t map_pt(const raster_t *r, pt_t p)
{
    pt_t out = { p.x * r->scale, p.y * r->scale };
    return out;
}

static void fill_polygon(raster_t *r, const pt_t *points, uint8_t count)
{
    for (int32_t py = 0; py < r->dim; py++) {
        const float y = ((float)py + 0.5f) / r->scale;
        for (int32_t px = 0; px < r->dim; px++) {
            const float x = ((float)px + 0.5f) / r->scale;
            bool inside = false;
            for (uint8_t i = 0, j = count - 1u; i < count; j = i++) {
                const pt_t a = points[i];
                const pt_t b = points[j];
                if ((a.y > y) != (b.y > y) &&
                    x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x) {
                    inside = !inside;
                }
            }
            if (inside) {
                r->cov[py * r->dim + px] = 255u;
            }
        }
    }
}

static void draw_polyline(raster_t *r, const polyline_t *line)
{
    for (uint8_t i = 0; i + 1u < line->count; i++) {
        draw_segment(r, map_pt(r, line->pts[i]), map_pt(r, line->pts[i + 1u]));
    }
}

static void draw_arc(raster_t *r, const arc_t *arc)
{
    const float sweep = arc->end_deg - arc->start_deg;
    const int32_t n = (int32_t)(fabsf(sweep) / 360.0f * 2.0f * 3.1415926f * arc->r *
                                r->scale / 0.5f) +
                      2;
    pt_t prev = { 0 };
    for (int32_t i = 0; i <= n; i++) {
        const float deg = arc->start_deg + sweep * (float)i / (float)n;
        const float rad = deg * 3.1415926f / 180.0f;
        pt_t p = {
            (arc->cx + arc->r * cosf(rad)) * r->scale,
            (arc->cy + arc->r * sinf(rad)) * r->scale,
        };
        if (i > 0) {
            draw_segment(r, prev, p);
        }
        prev = p;
    }
}

// 麦克风拾音头：圆角矩形（x8 y3 w8 h13 rx4）描边，用四边+四角圆弧逼近
static void draw_capsule(raster_t *r)
{
    const float x0 = 8.0f, y0 = 3.0f, w = 8.0f, h = 13.0f, cr = 4.0f;
    const pt_t edges[][2] = {
        { { x0 + cr, y0 }, { x0 + w - cr, y0 } },         // 上
        { { x0 + w, y0 + cr }, { x0 + w, y0 + h - cr } }, // 右
        { { x0 + w - cr, y0 + h }, { x0 + cr, y0 + h } }, // 下
        { { x0, y0 + h - cr }, { x0, y0 + cr } },         // 左
    };
    for (uint8_t i = 0; i < 4u; i++) {
        draw_segment(r, map_pt(r, edges[i][0]), map_pt(r, edges[i][1]));
    }
    const arc_t corners[] = {
        { x0 + w - cr, y0 + cr, cr, 270, 360 }, // 右上
        { x0 + w - cr, y0 + h - cr, cr, 0, 90 },  // 右下
        { x0 + cr, y0 + h - cr, cr, 90, 180 },    // 左下
        { x0 + cr, y0 + cr, cr, 180, 270 },       // 左上
    };
    for (uint8_t i = 0; i < 4u; i++) {
        draw_arc(r, &corners[i]);
    }
}

// H1 线性补充图标（2px 圆头描边、无填充块）：SD 外框＋3 针脚、蓝牙符文、5 柱声波、对勾、暂停双线
static const pt_t s_sd_outline_pts[] = {
    { 6.5f, 3 }, { 14.5f, 3 }, { 19, 7.5f }, { 19, 19.5f },
    { 18, 21 }, { 6, 21 }, { 5, 20 }, { 5, 5 }, { 6.5f, 3 },
};
static const pt_t s_sd_pin1_pts[] = { { 8.5f, 7 }, { 8.5f, 10 } };
static const pt_t s_sd_pin2_pts[] = { { 11.5f, 7 }, { 11.5f, 10 } };
static const pt_t s_sd_pin3_pts[] = { { 14.5f, 7 }, { 14.5f, 10 } };
static const polyline_t s_sd_lines[] = {
    { s_sd_outline_pts, 9 }, { s_sd_pin1_pts, 2 }, { s_sd_pin2_pts, 2 }, { s_sd_pin3_pts, 2 },
};
static const icon_path_t s_sd_path = { .lines = s_sd_lines, .line_count = 4 };

static const pt_t s_bt_pts[] = {
    { 7, 7 }, { 17, 17 }, { 12, 22 }, { 12, 2 }, { 17, 7 }, { 7, 17 },
};
static const polyline_t s_bt_lines[] = { { s_bt_pts, 6 } };
static const icon_path_t s_bt_path = { .lines = s_bt_lines, .line_count = 1 };

static const pt_t s_w1_pts[] = { { 4, 10 }, { 4, 14 } };
static const pt_t s_w2_pts[] = { { 8, 6 }, { 8, 18 } };
static const pt_t s_w3_pts[] = { { 12, 3 }, { 12, 21 } };
static const pt_t s_w4_pts[] = { { 16, 7 }, { 16, 17 } };
static const pt_t s_w5_pts[] = { { 20, 10 }, { 20, 14 } };
static const polyline_t s_wave_lines[] = {
    { s_w1_pts, 2 }, { s_w2_pts, 2 }, { s_w3_pts, 2 }, { s_w4_pts, 2 }, { s_w5_pts, 2 },
};
static const icon_path_t s_wave_path = { .lines = s_wave_lines, .line_count = 5 };

static const pt_t s_check_pts[] = { { 5.5f, 12.5f }, { 9.5f, 16.5f }, { 18.5f, 7.5f } };
static const polyline_t s_check_lines[] = { { s_check_pts, 3 } };
static const icon_path_t s_check_path = { .lines = s_check_lines, .line_count = 1 };

static const pt_t s_p1_pts[] = { { 9, 5 }, { 9, 19 } };
static const pt_t s_p2_pts[] = { { 15, 5 }, { 15, 19 } };
static const polyline_t s_pause_lines[] = { { s_p1_pts, 2 }, { s_p2_pts, 2 } };
static const icon_path_t s_pause_path = { .lines = s_pause_lines, .line_count = 2 };

// 小铃：原型 i-bell（M6 9a6 6 0 0 1 12 0c0 5 2 6 2 6H4s2-1 2-6Z + M10 19a2 2 0 0 0 4 0）
static const pt_t s_bell_body[] = {
    { 6, 9 }, { 6, 12 }, { 5, 14 }, { 4, 15 }, { 20, 15 }, { 19, 14 }, { 18, 12 }, { 18, 9 },
};
static const polyline_t s_bell_lines[] = { { s_bell_body, 8 } };
static const arc_t s_bell_arcs[] = {
    { 12, 9, 6, 180, 360 }, // 上半圆铃碗顶（y 向下坐标：180→360 经 270 为上半）
    { 12, 19, 2, 180, 0 },  // 铃舌下半弧（180→0 经 90 为下半）
};
static const icon_path_t s_bell_path = {
    .lines = s_bell_lines,
    .line_count = 1,
    .arcs = s_bell_arcs,
    .arc_count = 2,
};

static const icon_path_t *path_of(desk_icon_t icon)
{
    switch (icon) {
    case DESK_ICON_MIC:
        return &s_mic_path;
    case DESK_ICON_FLAG:
        return &s_flag_path;
    case DESK_ICON_ALERT:
        return &s_alert_path;
    case DESK_ICON_CHARGE:
        return &s_charge_path;
    case DESK_ICON_PILL:
        return &s_pill_path;
    case DESK_ICON_WIDGETS:
        return &s_grid_path;
    case DESK_ICON_NAV_HOME:
        return &s_nav_home_path;
    case DESK_ICON_NAV_LIST:
        return &s_nav_list_path;
    case DESK_ICON_NAV_SYNC:
        return &s_nav_sync_path;
    case DESK_ICON_NAV_SETTINGS:
        return &s_nav_gear_path;
    case DESK_ICON_SD:
        return &s_sd_path;
    case DESK_ICON_BT:
        return &s_bt_path;
    case DESK_ICON_WAVE:
        return &s_wave_path;
    case DESK_ICON_CHECK:
        return &s_check_path;
    case DESK_ICON_PAUSE:
        return &s_pause_path;
    case DESK_ICON_BELL:
        return &s_bell_path;
    case DESK_ICON_POWER:
    default:
        return &s_power_path;
    }
}

// draw_buf 池：canvas 析构不释放 draw_buf；按 (icon,size,color) 复用，避免动态
// 重建页面/提醒层时反复分配泄漏（同时保持 canvas 析构对 draw_buf 的安全引用）。
#define ICON_BUF_POOL 64u
typedef struct {
    bool used;
    desk_icon_t icon;
    uint16_t size;
    lv_color_t color;
    lv_draw_buf_t *buf;
} icon_buf_entry_t;
static icon_buf_entry_t s_icon_bufs[ICON_BUF_POOL];
static uint32_t s_pool_overflow;


static lv_draw_buf_t *icon_buf_lookup(desk_icon_t icon, uint16_t size, lv_color_t color)
{
    for (uint8_t i = 0; i < ICON_BUF_POOL; i++) {
        icon_buf_entry_t *e = &s_icon_bufs[i];
        if (e->used && e->icon == icon && e->size == size &&
            e->color.red == color.red && e->color.green == color.green &&
            e->color.blue == color.blue) {
            return e->buf;
        }
    }
    return NULL;
}

static void *icon_alloc_zero(size_t n)
{
#ifdef ESP_PLATFORM
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == NULL) {
        p = heap_caps_malloc(n, MALLOC_CAP_8BIT);
    }
#else
    void *p = malloc(n);
#endif
    if (p != NULL) {
        memset(p, 0, n);
    }
    return p;
}

static void icon_free(void *p)
{
    if (p == NULL) {
        return;
    }
#ifdef ESP_PLATFORM
    heap_caps_free(p);
#else
    free(p);
#endif
}

static lv_draw_buf_t *icon_buf_new(desk_icon_t icon, uint16_t size, lv_color_t color)
{
    const icon_path_t *path = path_of(icon);
    raster_t r;
    r.dim = (int32_t)size * ICON_SUPERSAMPLE;
    r.scale = (float)r.dim / ICON_VIEWBOX;
    r.stroke = (2.0f / ICON_VIEWBOX) * (float)r.dim / 2.0f; // 2px@24 等比，半径
    r.cov = calloc((size_t)r.dim * (size_t)r.dim, 1u);
    LV_ASSERT_MALLOC(r.cov);
    if (r.cov == NULL) {
        return NULL;
    }
    for (uint8_t i = 0; i < path->line_count; i++) {
        draw_polyline(&r, &path->lines[i]);
    }
    for (uint8_t i = 0; i < path->arc_count; i++) {
        draw_arc(&r, &path->arcs[i]);
    }
    if (path->fill_count >= 3u) {
        fill_polygon(&r, path->fill, path->fill_count);
    }
    if (path->close_capsule) {
        draw_capsule(&r);
    }

    // 图标像素缓冲放 PSRAM：内部 RAM 留给 BLE/NimBLE 初始化（2.16 实机证）
    const uint32_t stride = (uint32_t)size * 4u;
    const uint32_t data_size = stride * (uint32_t)size;
    lv_draw_buf_t *draw_buf = icon_alloc_zero(sizeof(lv_draw_buf_t));
    uint8_t *buf = icon_alloc_zero(data_size);
    LV_ASSERT_MALLOC(draw_buf);
    LV_ASSERT_MALLOC(buf);
    if (draw_buf == NULL || buf == NULL) {
        icon_free(draw_buf);
        icon_free(buf);
        free(r.cov);
        return NULL;
    }
    if (lv_draw_buf_init(draw_buf, size, size, LV_COLOR_FORMAT_ARGB8888, stride,
                         buf, data_size) != LV_RESULT_OK) {
        icon_free(draw_buf);
        icon_free(buf);
        free(r.cov);
        return NULL;
    }
    // LVGL 9 lv_color_t 为 8 位通道（blue/green/red）
    const uint8_t cr = color.red;
    const uint8_t cg = color.green;
    const uint8_t cb = color.blue;
    for (uint16_t y = 0; y < size; y++) {
        for (uint16_t x = 0; x < size; x++) {
            uint32_t acc = 0;
            for (uint8_t sy = 0; sy < ICON_SUPERSAMPLE; sy++) {
                for (uint8_t sx = 0; sx < ICON_SUPERSAMPLE; sx++) {
                    acc += r.cov[(y * ICON_SUPERSAMPLE + sy) * r.dim +
                                 (x * ICON_SUPERSAMPLE + sx)];
                }
            }
            const uint8_t a = (uint8_t)(acc / (ICON_SUPERSAMPLE * ICON_SUPERSAMPLE));
            uint8_t *px = buf + ((uint32_t)y * size + x) * 4u;
            px[0] = cb;
            px[1] = cg;
            px[2] = cr;
            px[3] = a;
        }
    }
    free(r.cov);

    for (uint8_t i = 0; i < ICON_BUF_POOL; i++) {
        if (!s_icon_bufs[i].used) {
            s_icon_bufs[i].used = true;
            s_icon_bufs[i].icon = icon;
            s_icon_bufs[i].size = size;
            s_icon_bufs[i].color = color;
            s_icon_bufs[i].buf = draw_buf;
            return draw_buf;
        }
    }
    s_pool_overflow++; // 池满兜底不入池：计数暴露给 sim 断言必须为 0（避免不可回收缓冲静默累积）
    return draw_buf;
}

static void icon_canvas_delete_cb(lv_event_t *e)
{
    // LVGL 9.6 canvas 析构会把 draw_buf 字段地址交给图片缓存；先在 DELETE 事件中
    // 解除引用，避免 lv_obj_clean/lv_obj_delete 间接触发无效图片源。池内缓冲继续静态复用。
    lv_canvas_t *canvas = lv_event_get_current_target(e);
    if (canvas != NULL) {
        canvas->draw_buf = NULL;
    }
}

lv_obj_t *desk_icon_create(lv_obj_t *parent, desk_icon_t icon, uint16_t size, lv_color_t color)
{
    lv_draw_buf_t *draw_buf = icon_buf_lookup(icon, size, color);
    if (draw_buf == NULL) {
        draw_buf = icon_buf_new(icon, size, color);
    }
    if (draw_buf == NULL) {
        return NULL;
    }
    lv_obj_t *canvas = lv_canvas_create(parent);
    lv_canvas_set_draw_buf(canvas, draw_buf);
    lv_obj_set_size(canvas, size, size);
    lv_obj_set_style_pad_all(canvas, 0, 0);
    lv_obj_set_scrollable(canvas, false);
    lv_obj_set_clickable(canvas, false);
    lv_obj_add_event_cb(canvas, icon_canvas_delete_cb, LV_EVENT_DELETE, NULL);
    return canvas;
}

void desk_icon_recolor(lv_obj_t *canvas, lv_color_t color)
{
    if (canvas == NULL) {
        return;
    }
    lv_draw_buf_t *buf = lv_canvas_get_draw_buf(canvas);
    if (buf == NULL || buf->header.cf != LV_COLOR_FORMAT_ARGB8888 || buf->data == NULL) {
        return;
    }
    for (uint32_t i = 0; i < buf->data_size; i += 4u) {
        buf->data[i] = color.blue;
        buf->data[i + 1u] = color.green;
        buf->data[i + 2u] = color.red;
    }
    for (uint8_t i = 0; i < ICON_BUF_POOL; i++) {
        if (s_icon_bufs[i].used && s_icon_bufs[i].buf == buf) {
            s_icon_bufs[i].color = color;
        }
    }
    lv_obj_invalidate(canvas);
}

void desk_icon_update(lv_obj_t *canvas, desk_icon_t icon, uint16_t size, lv_color_t color)
{
    if (canvas == NULL) {
        return;
    }
    lv_draw_buf_t *buf = icon_buf_lookup(icon, size, color);
    if (buf == NULL) {
        buf = icon_buf_new(icon, size, color);
    }
    if (buf == NULL) {
        return;
    }
    lv_canvas_set_draw_buf(canvas, buf);
    lv_obj_set_size(canvas, size, size);
    lv_obj_invalidate(canvas);
}

lv_obj_t *desk_symbol_create(lv_obj_t *parent, const char *symbol, const lv_font_t *font,
                             lv_color_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, symbol);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
    return label;
}

uint32_t desk_icons_pool_overflow_count(void)
{
    return s_pool_overflow;
}

uint32_t desk_icons_pool_used_count(void)
{
    uint32_t n = 0;
    for (uint8_t i = 0; i < ICON_BUF_POOL; i++) {
        if (s_icon_bufs[i].used) {
            n++;
        }
    }
    return n;
}
