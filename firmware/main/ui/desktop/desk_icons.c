// Beecord 2.16 桌面图标实现（desk_icons.c）。
// 光栅化：24×24 视图盒路径 → 4× 超采样覆盖率 → 盒式滤波降到目标尺寸，
// 输出 ARGB8888 canvas（透明底 + 着色描边／填充）。描边宽度随尺寸等比（2px@24）。
#include "desk_icons.h"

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
    case DESK_ICON_POWER:
    default:
        return &s_power_path;
    }
}

lv_obj_t *desk_icon_create(lv_obj_t *parent, desk_icon_t icon, uint16_t size, lv_color_t color)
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

    lv_draw_buf_t *draw_buf = lv_draw_buf_create(size, size, LV_COLOR_FORMAT_ARGB8888, size * 4u);
    LV_ASSERT_MALLOC(draw_buf);
    if (draw_buf == NULL) {
        free(r.cov);
        return NULL;
    }
    uint8_t *buf = (uint8_t *)draw_buf->data;
    memset(buf, 0, (uint32_t)size * size * 4u);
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

    lv_obj_t *canvas = lv_canvas_create(parent);
    lv_canvas_set_draw_buf(canvas, draw_buf);
    lv_obj_set_size(canvas, size, size);
    lv_obj_set_style_pad_all(canvas, 0, 0);
    lv_obj_set_scrollable(canvas, false);
    lv_obj_set_clickable(canvas, false);
    return canvas;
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
