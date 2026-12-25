// 桌面 sim 体检后端辅助（仅桌面 sim 编译）：实现 pwrw_test_esp.h 同名接口并提供场景注入入口。
#pragma once

#include <stdbool.h>

#include "sys/pwrw_test_esp.h"

#ifdef __cplusplus
extern "C" {
#endif

void pwrw_test_sim_reset(void);
pwrw_test_esp_status_t *pwrw_test_sim_edit(void);
void pwrw_test_sim_commit(void);
void pwrw_test_sim_set_frozen(bool frozen);

void pwrw_test_sim_make_slot(pwrw_test_report_slot_t *slot, const char *csv_name,
                             uint32_t requested_s, uint32_t elapsed_s, uint32_t eff_s, uint32_t lit_s,
                             uint16_t vbat_start, uint16_t vbat_end, int32_t pct_s, int32_t pct_e,
                             double slope, bool has_slope, uint8_t status, uint8_t reason);

#ifdef __cplusplus
}
#endif
