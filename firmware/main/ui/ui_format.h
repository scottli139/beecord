// Beecord 设备 UI 共享格式化助手（ui_format.h）。
// 时长/容量/文件起录时间解析为纯逻辑，手表（scr_*）与桌面（desk_*）页面共用；
// 硬件无关，宿主可测（test_host test_ui_format）。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// 毫秒时长 → "MM:SS"（>=1 小时为 "HH:MM:SS"）
void ui_format_duration(uint32_t duration_ms, char *out, size_t cap);

// 字节数 → "N B" / "N KB" / "N.N MB"
void ui_format_size(uint32_t size, char *out, size_t cap);

// 从录音文件 ID 解析起录时间（"REC_YYYYMMDD_HHMMSS_…" → "MM-DD HH:MM"）。
// 起录时间只在文件名时间戳可信时展示（ux-desktop §4.3）；RTC 无效期的
// UUID 派生名不匹配该模式，返回 false，调用方省略日期段而非编造。
bool ui_format_file_date(const char *file_id, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
