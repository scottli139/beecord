// W2 电源与诊断二级页（电源主页 / 异常复盘 / 待机体检 / 诊断导出）与小组件电源卡模型。
// 仅 2.16 目标与桌面 sim 编译（BEECORD_HAS_PWR_WIDGET）；视觉与交互依据 ux-desktop-2.16.md §4.10、
// PLAN §4/§5/§7 与 prototype/desktop-2.16.html 的 32 个 pwr- 场景。
// 页面在生命周期内只创建一次全部 LVGL 对象，运行期只做文本/颜色/hidden 复用更新，零 lv_obj_clean/malloc；
// 所有上屏模型文案经真实 pwrw_model / pwrw_review / pwrw_test 纯逻辑计算，不在页面内复制分类规则。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "desk_wcard.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

// 由 desk_shell_create 一次性调用：传入 4 个二级页根容器并预建各自全部子对象。
void desk_pwr_create_pages(lv_obj_t *page_pwr, lv_obj_t *page_review,
                           lv_obj_t *page_test, lv_obj_t *page_export);
void desk_pwr_apply_theme(void);
void desk_pwr_render(void); // 100ms 模型泵调用，仅刷新当前可见 W2 子页（含页面进入边沿请求）
void desk_pwr_perf_stats(uint32_t *out_calls, uint32_t *out_sum_us, uint32_t *out_max_us,
                         bool reset_counters); // 只读性能计数；reset_counters=true 清零计数
int32_t desk_pwr_debug_scroll_y(void);
void *desk_pwr_debug_body_obj(void);
uint32_t desk_pwr_debug_action_calls(void);

// 小组件「电源状态」贴纸卡模型与脏检查签名（供 desk_widgets.c 在 LVGL 上下文调用）。
// big/sub/pill/desc 为调用方槽位缓冲（对应 desk_widgets s_state/s_meta/s_pill/s_desc）。
void desk_pwr_fill_wcard_model(wcard_model_t *m, char *big, size_t big_cap,
                               char *sub, size_t sub_cap, char *pill, size_t pill_cap,
                               char *desc, size_t desc_cap);
uint32_t desk_pwr_card_sig(void);
desk_page_t desk_pwr_card_target_page(void);

// 页面入口函数（在调用 desk_shell_navigate 前设置好来源/类型状态）。
void desk_pwr_open_home(void);                // 从电源卡等进入电源主页（< 小组件）
void desk_pwr_open_review_current(void);      // 未读复盘卡 / 主页未读横幅进入当前复盘详情
void desk_pwr_open_export(bool from_settings); // true=来自设置入口，false=来自电源/复盘入口
bool desk_pwr_export_from_settings(void);     // 供 desk_shell 导航高亮（settings/widgets）判定

#ifndef ESP_PLATFORM
// ---------- 仿真专用辅助（不进目标固件符号表） ----------
// 场景装配前复位本模块内部 UI 状态，并联动 sim 桥桩复位默认假快照。
void desk_pwr_sim_reset_for_scene(void);

// 装配 32 个 pwr- 原型同名场景之一（非 pwr- 名返回 false）；页面导航与模型状态均由真实函数驱动。
bool desk_pwr_sim_apply_scene(const char *scene_name);

// 指针符号 op 对象解析（op 52..77；op 52 为小组件电源卡由 sim_pointer 单独处理）。
lv_obj_t *desk_pwr_sim_op_obj(uint8_t op);

// 仿真专用事件/状态入口（供 flows 或模拟重启触发使用；--ptr 优先走真实触摸点击）。
void desk_pwr_sim_set_test_running(bool running, uint32_t remain_s);
void desk_pwr_sim_set_test_view_report(uint32_t elapsed_s, uint32_t eff_off_s, uint32_t lit_s,
                                       bool stopped, const char *end_reason);
void desk_pwr_sim_set_last_report(const char *slope_text);

// 仿真测试动作（经 sim --act ms:105:id 调用，驱动外部状态变化或模拟重启）
void desk_pwr_sim_act(uint8_t act, int32_t arg);

// --expect-at 的 w2- 前缀时间/状态 token 求值（不认识返回 false 并打印提示由调用方统一处理）。
bool desk_pwr_sim_eval_token(const char *tok);

// 常用只读观测（断言/脚本辅助）
int desk_pwr_sim_test_view(void);          // 0=intro 1=running 2=report
uint8_t desk_pwr_sim_test_dur_min(void);
bool desk_pwr_sim_test_has_last_report(void);
int desk_pwr_sim_export_stage(void);       // 0=confirm 1=running 2=done 3=partial
bool desk_pwr_sim_export_redact(void);
bool desk_pwr_sim_btn_disabled(uint8_t op); // 指定 op 按钮当前是否处于禁用态（非按钮返回 false）
#endif

#ifdef __cplusplus
}
#endif
