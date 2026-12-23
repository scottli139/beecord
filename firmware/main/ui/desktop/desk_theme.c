// Beecord 2.16 桌面主题实现（P1）：只读调色板 + 当前引用，无运行期资源包。
#include "desk_theme.h"

#include <string.h>

#include "desk_shell.h"
#include "sys/settings.h"

#define RGB(r, g, b) LV_COLOR_MAKE(r, g, b)
#define HEX(v) RGB(((v) >> 16) & 0xFF, ((v) >> 8) & 0xFF, (v) & 0xFF)

static const desk_palette_t s_palettes[DESK_THEME_COUNT] = {
    [DESK_THEME_CLASSIC] = {
        .bg = HEX(0x000000), .card = HEX(0x1C1C1E), .card2 = HEX(0x2C2C2E),
        .text = HEX(0xECECF1), .text2 = HEX(0x9A9AA2),
        .action = HEX(0xF5A623), .on_action = HEX(0x101014), .accent = HEX(0xF5A623),
        .recording = HEX(0xE5484D), .danger_action = HEX(0xE5484D), .on_danger = HEX(0xFFFFFF),
        .sync = HEX(0x0A84FF), .sync_action = HEX(0x0A84FF),
        .success = HEX(0x30D158), .warning = HEX(0xFF9F0A), .line = HEX(0x2A2A2D),
        .danger_bg = HEX(0x321719), .danger_text = HEX(0xFFB3B6),
        .notice_bg = HEX(0x302711), .notice_text = HEX(0xFFD48A),
        .success_bg = HEX(0x1B3322), .info_bg = HEX(0x162A44), .info_text = HEX(0x7AB8FF),
        .nav_bg = HEX(0x121214), .nav_active = HEX(0x2B2417), .nav_border = HEX(0x29292D),
        .control_border = HEX(0x4A4A50), .toast_bg = HEX(0x2C2C2E),
        .toast_border = HEX(0x414146), .scrim = HEX(0x000000), .amber_soft = HEX(0x342A16),
        .toast_opa = 248, .scrim_opa = 194, .card_border = false,
        .badge_violet_bg = HEX(0x2A2440), .badge_violet_text = HEX(0xC4B5FD),
        .action_pressed = HEX(0xE0961A), .danger_card_pressed = HEX(0x3B1B1E),
        .notice_card_pressed = HEX(0x3D3216),
    },
    [DESK_THEME_PORCELAIN] = {
        .bg = HEX(0xF7F7F8), .card = HEX(0xFFFFFF), .card2 = HEX(0xECECEF),
        .text = HEX(0x101014), .text2 = HEX(0x5D5D64),
        .action = HEX(0xF5A623), .on_action = HEX(0x101014), .accent = HEX(0x8A5200),
        .recording = HEX(0xC9343C), .danger_action = HEX(0xC9343C), .on_danger = HEX(0xFFFFFF),
        .sync = HEX(0x0066CC), .sync_action = HEX(0x0066CC),
        .success = HEX(0x166B46), .warning = HEX(0xA85000), .line = HEX(0xDDDDE2),
        .danger_bg = HEX(0xFBE4E3), .danger_text = HEX(0xA92D35),
        .notice_bg = HEX(0xFFF0D4), .notice_text = HEX(0x7A4A00),
        .success_bg = HEX(0xDCF2E5), .info_bg = HEX(0xDEEBFA), .info_text = HEX(0x005BB5),
        .nav_bg = HEX(0xFFFFFF), .nav_active = HEX(0xFBE9C8), .nav_border = HEX(0xDDDDE2),
        .control_border = HEX(0xC5C5CA), .toast_bg = HEX(0xFFFFFF),
        .toast_border = HEX(0xC5C5CA), .scrim = HEX(0x101014), .amber_soft = HEX(0xFFF0D4),
        .toast_opa = 248, .scrim_opa = 97, .card_border = true,
        .badge_violet_bg = HEX(0xEEEAFE), .badge_violet_text = HEX(0x5B3EC8),
        .action_pressed = HEX(0xE0961A), .danger_card_pressed = HEX(0xF8DAD8),
        .notice_card_pressed = HEX(0xFCE4B4),
    },
    [DESK_THEME_GRAPHITE] = {
        .bg = HEX(0x141416), .card = HEX(0x242427), .card2 = HEX(0x323237),
        .text = HEX(0xF7F7F8), .text2 = HEX(0xB8B8C0),
        .action = HEX(0xF5A623), .on_action = HEX(0x101014), .accent = HEX(0xF5A623),
        .recording = HEX(0xFF6B72), .danger_action = HEX(0xD93642), .on_danger = HEX(0xFFFFFF),
        .sync = HEX(0x57A5FF), .sync_action = HEX(0x0066CC),
        .success = HEX(0x30D158), .warning = HEX(0xFF9F0A), .line = HEX(0x3A3A40),
        .danger_bg = HEX(0x3B1D22), .danger_text = HEX(0xFFB3B6),
        .notice_bg = HEX(0x382D17), .notice_text = HEX(0xFFD48A),
        .success_bg = HEX(0x1B3322), .info_bg = HEX(0x162A44), .info_text = HEX(0x7AB8FF),
        .nav_bg = HEX(0x1D1D21), .nav_active = HEX(0x3A2D16), .nav_border = HEX(0x3A3A40),
        .control_border = HEX(0x55555D), .toast_bg = HEX(0x323236),
        .toast_border = HEX(0x55555D), .scrim = HEX(0x000000), .amber_soft = HEX(0x382D17),
        .toast_opa = 248, .scrim_opa = 168, .card_border = false,
        .badge_violet_bg = HEX(0x2C2547), .badge_violet_text = HEX(0xC9BCFF),
        .action_pressed = HEX(0xE0961A), .danger_card_pressed = HEX(0x472125),
        .notice_card_pressed = HEX(0x47391C),
    },
};

static desk_theme_id_t s_current = DESK_THEME_PORCELAIN;
static desk_theme_id_t s_effective = DESK_THEME_PORCELAIN;

const desk_palette_t *desk_theme_palette(void)
{
    return &s_palettes[s_effective];
}

desk_theme_id_t desk_theme_current(void)
{
    return s_current;
}

desk_theme_id_t desk_theme_effective(void)
{
    return s_effective;
}

void desk_theme_sync_page(void)
{
    s_effective = s_current;
}

bool desk_theme_set(desk_theme_id_t id)
{
    if (id < 0 || id >= DESK_THEME_COUNT) {
        return false;
    }
    s_current = id;
    desk_theme_sync_page();
    desk_shell_refresh_theme();
    return true;
}

void desk_theme_load_saved(void)
{
    const uint8_t saved = settings_get_u8(SETTINGS_THEME);
    const desk_theme_id_t id = saved == (uint8_t)DESK_THEME_GRAPHITE
                                   ? DESK_THEME_GRAPHITE
                                   : DESK_THEME_PORCELAIN;
    (void)desk_theme_set(id);
}

bool desk_theme_from_name(const char *name, desk_theme_id_t *out)
{
    if (name == NULL || out == NULL) {
        return false;
    }
    for (int i = 0; i < DESK_THEME_COUNT; i++) {
        if (strcmp(name, desk_theme_name((desk_theme_id_t)i)) == 0) {
            *out = (desk_theme_id_t)i;
            return true;
        }
    }
    return false;
}

const char *desk_theme_name(desk_theme_id_t id)
{
    switch (id) {
    case DESK_THEME_CLASSIC:
        return "classic";
    case DESK_THEME_PORCELAIN:
        return "porcelain";
    case DESK_THEME_GRAPHITE:
        return "graphite";
    default:
        return "unknown";
    }
}

const char *desk_theme_label(desk_theme_id_t id)
{
    switch (id) {
    case DESK_THEME_CLASSIC:
        return "经典暗色";
    case DESK_THEME_PORCELAIN:
        return "暖瓷";
    case DESK_THEME_GRAPHITE:
        return "石墨";
    default:
        return "未知";
    }
}

bool desk_theme_is_modern(void)
{
    return s_effective != DESK_THEME_CLASSIC;
}

uint16_t desk_theme_nav_height(void)
{
    return desk_theme_is_modern() ? 68u : 64u;
}

uint16_t desk_theme_content_pad_bottom(void)
{
    return desk_theme_is_modern() ? 92u : 88u;
}

uint16_t desk_theme_clock_height(void)
{
    return desk_theme_is_modern() ? 100u : 84u;
}

uint16_t desk_theme_record_button_height(void)
{
    return desk_theme_is_modern() ? 76u : 68u;
}

uint16_t desk_theme_stat_height(void)
{
    return desk_theme_is_modern() ? 70u : 62u;
}

uint16_t desk_theme_recent_height(void)
{
    return desk_theme_is_modern() ? 64u : 54u;
}

uint16_t desk_theme_notice_height(void)
{
    return desk_theme_is_modern() ? 40u : 34u;
}

uint16_t desk_theme_page_head_height(void)
{
    return desk_theme_is_modern() ? 52u : 48u;
}

uint16_t desk_theme_setting_row_height(void)
{
    return desk_theme_is_modern() ? 56u : 48u;
}

uint16_t desk_theme_file_row_height(void)
{
    return desk_theme_is_modern() ? 76u : 64u;
}

uint16_t desk_theme_file_row_stride(void)
{
    return desk_theme_file_row_height() + 8u;
}

uint16_t desk_theme_list_summary_height(void)
{
    return desk_theme_is_modern() ? 30u : 28u;
}

uint16_t desk_theme_list_footer_height(void)
{
    return desk_theme_is_modern() ? 24u : 22u;
}

uint16_t desk_theme_sync_button_height(void)
{
    return desk_theme_is_modern() ? 52u : 48u;
}
