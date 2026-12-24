// 屏幕方向姿态判定纯逻辑（orient_policy.h）：0° / 180° 两档自动翻转与手动锁定。
// 硬件无关：不依赖 ESP / FreeRTOS / LVGL 头，输入三轴加速度原始值（LSB），输出是否倒置。
//
// 坐标约定：
// - 加速度计静止时输出比力（指向"上"），故屏幕顶部朝天的正立姿态下，沿屏幕顶部方向的
//   分量 up = raw[up_axis] * up_sign 为正（约 +1g）；倒立 180° 时 up 约为 -1g。
// - 分类判据（整数比较，无浮点）：
//     up > 0 且 2*up² >= norm²  → 正立候选（返回 0）：偏离正立天顶不超过 45°；
//     up < 0 且 2*up² >= norm²  → 倒立候选（返回 1）：偏离倒立天底不超过 45°；
//     其余（平放桌面、45°~135° 过渡斜放）→ 返回 -1（保持当前方向）。
// - 自动模式迟滞：只有候选方向与当前方向不同且连续 confirm_samples 次一致才翻转；
//   落入保持区或回到当前方向立即清零候选计数，天然防抖且平放不乱翻。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define ORIENT_DEFAULT_CONFIRM_SAMPLES 4u
#define ORIENT_DEFAULT_UP_AXIS 1
#define ORIENT_DEFAULT_UP_SIGN 1

typedef enum {
    ORIENT_MODE_AUTO = 0,      // 按重力自动在 0° / 180° 间切换
    ORIENT_MODE_FORCE_0 = 1,   // 锁定 0°（基准正向）
    ORIENT_MODE_FORCE_180 = 2  // 锁定 180°（倒置）
} orient_mode_t;

typedef struct {
    int up_axis; // 0=ax, 1=ay, 2=az：沿屏幕顶部（正放上方）方向的 IMU 原始轴
    int up_sign; // +1 或 -1
} orient_axis_map_t;

typedef struct {
    orient_mode_t mode;
    bool inverted;              // 当前应生效方向：false=0°，true=180°
    orient_axis_map_t map;
    uint8_t confirm_samples;
    uint8_t candidate_inverted; // 当前累计候选方向（0/1）
    uint8_t candidate_count;    // 当前连续命中计数
} orient_policy_t;

void orient_policy_init(orient_policy_t *p, int up_axis, int up_sign);
void orient_policy_clear_candidate(orient_policy_t *p);
void orient_policy_set_axis_map(orient_policy_t *p, int up_axis, int up_sign);
// 设置模式并立即落实对应方向（FORCE_0/180 立即设定，AUTO 保持当前方向）；
// 返回 true 表示 p->inverted 较调用前发生了变化。
bool orient_policy_set_mode(orient_policy_t *p, orient_mode_t mode);
bool orient_policy_set_inverted_now(orient_policy_t *p, bool inverted);

// 纯几何分类：返回 0（正立）、1（倒立）或 -1（保持/不明确）。
int orient_policy_classify(const orient_policy_t *p, int16_t ax, int16_t ay, int16_t az);

// 输入一次有效样本推进策略；返回 true 表示 p->inverted 较调用前发生了变化。
// 输出 out_inverted（非 NULL 时）始终写入当前应生效方向。
bool orient_policy_feed(orient_policy_t *p, int16_t ax, int16_t ay, int16_t az, bool *out_inverted);

#ifdef __cplusplus
}
#endif
