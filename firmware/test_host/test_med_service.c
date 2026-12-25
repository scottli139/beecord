// med_service 宿主单测（W1 T2.2）：注入时钟/存储/录音/提示音钩子，覆盖状态机、
// 提醒节奏与稍后/上限/错过、设备动作与回改、时间护栏与 TIME_SET、OTA busy、
// 录音期延迟落盘与补写、跨午夜宽限 carry、只读状态与快照。
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "med_service.h"
#include "med_proto.h"
#include "buzz_proto.h"
#include "test.h"

// ---------- 内存持久化后端 ----------

#define MEM_KEYS 12
#define MEM_BLOB_MAX MED_STORE_BLOB_MAX

typedef struct {
    bool used;
    char key[16];
    uint32_t len;
    uint8_t data[MEM_BLOB_MAX];
} mem_blob_t;

typedef struct {
    mem_blob_t keys[MEM_KEYS];
    bool fail_save;
    int save_count;
    int erase_count;
} mem_io_t;

static mem_io_t s_mem;

static mem_blob_t *mem_find(const char *key)
{
    for (int i = 0; i < MEM_KEYS; i++) {
        if (s_mem.keys[i].used && strcmp(s_mem.keys[i].key, key) == 0) {
            return &s_mem.keys[i];
        }
    }
    return NULL;
}

static int mem_load(void *ctx, const char *key, uint8_t *buf, uint32_t cap)
{
    (void)ctx;
    mem_blob_t *b = mem_find(key);
    if (b == NULL || b->len > cap) {
        return -1;
    }
    memcpy(buf, b->data, b->len);
    return (int)b->len;
}

static int mem_save(void *ctx, const char *key, const uint8_t *buf, uint32_t len)
{
    (void)ctx;
    s_mem.save_count++;
    if (s_mem.fail_save || len > MEM_BLOB_MAX || strlen(key) > 15u) {
        return -1;
    }
    mem_blob_t *b = mem_find(key);
    if (b == NULL) {
        for (int i = 0; i < MEM_KEYS; i++) {
            if (!s_mem.keys[i].used) {
                b = &s_mem.keys[i];
                memset(b, 0, sizeof(*b));
                b->used = true;
                snprintf(b->key, sizeof(b->key), "%s", key);
                break;
            }
        }
    }
    if (b == NULL) {
        return -1;
    }
    memcpy(b->data, buf, len);
    b->len = len;
    return 0;
}

static int mem_erase(void *ctx, const char *key)
{
    (void)ctx;
    mem_blob_t *b = mem_find(key);
    if (b != NULL) {
        b->used = false;
    }
    s_mem.erase_count++;
    return 0;
}

static const med_store_io_t s_io = {.load = mem_load, .save = mem_save, .erase = mem_erase};

// ---------- 注入钩子状态 ----------

static med_service_clock_t s_clock;
static bool s_rec_busy;
static bool s_fw_busy;
static int64_t s_last_trusted;
static int s_trusted_sets;
static med_snapshot_t s_snap;
static int s_snap_count;
static int s_beep_count;

static void hook_read_clock(void *ctx, med_service_clock_t *out)
{
    (void)ctx;
    *out = s_clock;
}

static bool hook_rec_busy(void *ctx)
{
    (void)ctx;
    return s_rec_busy;
}

static bool hook_fw_busy(void *ctx)
{
    (void)ctx;
    return s_fw_busy;
}

static int64_t hook_get_trusted(void *ctx)
{
    (void)ctx;
    return s_last_trusted;
}

static void hook_set_trusted(void *ctx, int64_t epoch_ms)
{
    (void)ctx;
    s_last_trusted = epoch_ms;
    s_trusted_sets++;
}

static void hook_publish(void *ctx, const med_snapshot_t *snap)
{
    (void)ctx;
    s_snap = *snap;
    s_snap_count++;
}

static void hook_beep(void *ctx)
{
    (void)ctx;
    s_beep_count++;
}

static const med_service_hooks_t s_hooks = {
    .ctx = NULL,
    .read_clock = hook_read_clock,
    .recorder_busy = hook_rec_busy,
    .fw_busy = hook_fw_busy,
    .get_last_trusted_ms = hook_get_trusted,
    .set_last_trusted_ms = hook_set_trusted,
    .publish = hook_publish,
    .play_medication_beep = hook_beep,
};

// ---------- 时钟/计划构造 ----------

static void set_clock(int year, int mon, int day, int hour, int min, int sec)
{
    memset(&s_clock, 0, sizeof(s_clock));
    s_clock.rtc_valid = true;
    s_clock.time_synced = true;
    s_clock.utc_offset_min = 480; // UTC+8
    s_clock.local.year = (uint16_t)year;
    s_clock.local.month = (uint8_t)mon;
    s_clock.local.day = (uint8_t)day;
    s_clock.local.hour = (uint8_t)hour;
    s_clock.local.minute = (uint8_t)min;
    s_clock.local.second = (uint8_t)sec;
    s_clock.uptime_ms = rtc_datetime_to_epoch(&s_clock.local) * 1000LL;
}

static int64_t local_ms(int year, int mon, int day, int hour, int min, int sec)
{
    rtc_datetime_t dt = {
        .year = (uint16_t)year, .month = (uint8_t)mon, .day = (uint8_t)day,
        .hour = (uint8_t)hour, .minute = (uint8_t)min, .second = (uint8_t)sec,
    };
    return (rtc_datetime_to_epoch(&dt) - 480LL * 60LL) * 1000LL;
}

static void setup(void)
{
    memset(&s_mem, 0, sizeof(s_mem));
    memset(&s_snap, 0, sizeof(s_snap));
    s_snap_count = 0;
    s_beep_count = 0;
    s_trusted_sets = 0;
    s_last_trusted = 0;
    s_rec_busy = false;
    s_fw_busy = false;
    set_clock(2026, 12, 16, 7, 0, 0);
    med_service_init(&s_io, NULL, &s_hooks);
}

static size_t plan_json(char *out, size_t cap, uint32_t version, const char *hhmm,
                        bool enabled, int days_mask)
{
    return (size_t)snprintf(
        out, cap,
        "{\"planVersion\":%u,\"slots\":[{\"slotId\":\"0123456789abcdef0123456789abcdef\","
        "\"label\":\"Breakfast\",\"localTime\":\"%s\",\"daysMask\":%d,\"enabled\":%s,"
        "\"items\":[{\"itemId\":\"fedcba9876543210fedcba9876543210\",\"name\":\"VitD\","
        "\"dose\":\"1\"},{\"itemId\":\"11111111111111111111111111111111\","
        "\"name\":\"FishOil\",\"dose\":\"\"}]}]}",
        (unsigned)version, hhmm, days_mask, enabled ? "true" : "false");
}

static uint8_t s_resp[4096];

static int send_cmd(uint8_t type, const char *json)
{
    const uint32_t len = json != NULL ? (uint32_t)strlen(json) : 0u;
    const int n = med_service_handle_command(type, (const uint8_t *)json, len, s_resp,
                                             sizeof(s_resp) - 1u);
    if (n >= 0) {
        s_resp[n] = '\0';
    } else {
        s_resp[0] = '\0';
    }
    return n;
}

static int apply_plan(uint32_t version, const char *hhmm, bool enabled, int days_mask)
{
    char req[1200];
    plan_json(req, sizeof(req), version, hhmm, enabled, days_mask);
    const int n = send_cmd(BUZZ_TYPE_MED_PLAN_SET_REQ, req);
    return n > 0 && strstr((const char *)s_resp, "\"status\":\"ok\"") != NULL ? 0 : -1;
}

static void expect_resp(const char *needle)
{
    if (strstr((const char *)s_resp, needle) == NULL) {
        printf("  resp missing [%s]: %s\n", needle, (const char *)s_resp);
    }
    CHECK(strstr((const char *)s_resp, needle) != NULL);
}

static med_service_status_t get_status(void)
{
    med_service_status_t st;
    med_service_get_status(&st);
    return st;
}

// ---------- 用例 ----------

static void test_init_state_and_plan_commands(void)
{
    setup();
    CHECK(s_snap.time_valid == 1u);
    CHECK(s_snap.has_plan == 0u);
    CHECK(strcmp(s_snap.local_date, "2026-12-16") == 0);
    CHECK(strcmp(s_snap.local_time, "07:00") == 0);
    CHECK(s_snap.prompt_slot == -1);

    CHECK(send_cmd(BUZZ_TYPE_MED_STATE_REQ, NULL) > 0);
    expect_resp("\"planVersion\":0");
    expect_resp("\"planDigest\":\"00000000\"");
    expect_resp("\"timeValid\":true");
    expect_resp("\"timeSuspect\":false");
    expect_resp("\"localDate\":\"2026-12-16\"");
    expect_resp("\"localTime\":\"07:00\"");
    expect_resp("\"slotCount\":0");
    expect_resp("\"unsavedCount\":0");

    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    expect_resp("\"status\":\"ok\"");
    expect_resp("\"planVersion\":1");
    CHECK(s_snap.has_plan == 1u);
    CHECK(s_snap.slot_count == 1u);
    CHECK(s_snap.slots[0].item_count == 2u);
    CHECK(strcmp(s_snap.slots[0].label, "Breakfast") == 0);
    CHECK(strcmp(s_snap.slots[0].local_time, "08:00") == 0);
    CHECK(s_snap.slots[0].active_today == 1u);

    CHECK(send_cmd(BUZZ_TYPE_MED_PLAN_GET_REQ, NULL) > 0);
    expect_resp("\"status\":\"ok\"");
    expect_resp("\"label\":\"Breakfast\"");
    expect_resp("\"localTime\":\"08:00\"");
    expect_resp("\"name\":\"FishOil\"");

    // 同版本同内容幂等；同版本不同内容冲突 4601
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    CHECK(apply_plan(1, "09:00", true, 127) < 0); // in-payload error
    expect_resp("\"code\":4601");

    // 重启：从同一存储重载计划
    med_service_init(&s_io, NULL, &s_hooks);
    CHECK(send_cmd(BUZZ_TYPE_MED_PLAN_GET_REQ, NULL) > 0);
    expect_resp("\"planVersion\":1");
    expect_resp("\"label\":\"Breakfast\"");
}

static void test_reminder_cadence_max_and_miss(void)
{
    setup();
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    const int64_t due = local_ms(2026, 12, 16, 8, 0, 0);

    set_clock(2026, 12, 16, 7, 59, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 0);
    CHECK_EQ_INT(s_snap.prompt_active, 0u);
    CHECK_EQ_INT(get_status().rem_count, 1u); // 已有今日未终态时段的 rem 簿记

    // 到点首次提示
    set_clock(2026, 12, 16, 8, 0, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 1);
    CHECK_EQ_INT(s_snap.prompt_active, 1u);
    CHECK_EQ_INT(s_snap.prompt_slot, 0);
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 1u);
    // 同一拍重复 tick 不重复提示
    set_clock(2026, 12, 16, 8, 0, 5);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 1);
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 1u);

    // T+10/T+20/T+30 重提，共 4 次
    set_clock(2026, 12, 16, 8, 10, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 2);
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 2u);
    set_clock(2026, 12, 16, 8, 20, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 3);
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 3u);
    set_clock(2026, 12, 16, 8, 30, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 4);
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 4u);

    // 达上限不再提示；宽限内仍显示待处理
    set_clock(2026, 12, 16, 8, 40, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 4);
    CHECK_EQ_INT(s_snap.prompt_active, 1u);
    CHECK_EQ_INT(s_snap.unsaved_count, 0u);

    // 到 due+60min：为未终态项写自动 missed（updatedAt=due+60min）
    set_clock(2026, 12, 16, 9, 0, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 4);
    CHECK_EQ_INT(s_snap.prompt_active, 0u);
    CHECK_EQ_INT(s_snap.buffered_count, 2u);
    CHECK_EQ_INT(s_snap.today_count, 2u);
    CHECK_EQ_INT(s_snap.slots[0].agg, 3u); // MED_AGG_MISSED
    CHECK_EQ_INT(s_snap.slots[0].final_count, 2u);
    CHECK_EQ_INT(s_snap.slots[0].items[0].status, MED_STATUS_MISSED);
    CHECK((s_snap.slots[0].items[0].flags & MED_SNAP_ITEM_AUTO) != 0u);
    CHECK_EQ_INT(s_snap.slots[0].items[0].updated_at_s, (uint32_t)((due + MED_MISS_AFTER_MS) / 1000LL));
    CHECK_EQ_INT(get_status().max_seq, 2u);

    CHECK(send_cmd(BUZZ_TYPE_MED_EVENTS_REQ, "{\"sinceSeq\":0,\"limit\":12}") > 0);
    expect_resp("\"status\":\"ok\"");
    expect_resp("\"status\":\"missed\"");
    expect_resp("\"auto\":true");
    expect_resp("\"origin\":\"device\"");
    expect_resp("\"revision\":1");

    // 之后 tick 不再产生事件
    set_clock(2026, 12, 16, 9, 5, 0);
    med_service_tick();
    CHECK_EQ_INT(s_snap.buffered_count, 2u);
    CHECK_EQ_INT(s_beep_count, 4);
}

static void test_snooze_rules(void)
{
    setup();
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    const med_action_t snooze = {
        .kind = MED_ACTION_SNOOZE, .slot_index = 0, .item_index = MED_ACTION_ITEM_ALL,
    };
    // 未到点：稍后拒绝
    set_clock(2026, 12, 16, 7, 59, 0);
    CHECK(med_service_apply_action(&snooze) < 0);

    set_clock(2026, 12, 16, 8, 0, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 1);
    CHECK_EQ_INT(med_service_apply_action(&snooze), 0);
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 1u); // 稍后不增加次数
    CHECK_EQ_INT(s_snap.slots[0].snoozed, 1u);
    CHECK_EQ_INT(s_snap.slots[0].agg, 7u); // MED_AGG_SNOOZED（已到点、已稍后）
    CHECK_EQ_INT(s_beep_count, 1);
    CHECK_EQ_INT(s_snap.prompt_active, 0u); // 稍后中隐藏提醒层

    // 08:09:59 不响；08:10:00 稍后到点：提示并计一次
    set_clock(2026, 12, 16, 8, 9, 59);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 1);
    CHECK_EQ_INT(s_snap.prompt_active, 0u);
    set_clock(2026, 12, 16, 8, 10, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 2);
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 2u);
    CHECK_EQ_INT(s_snap.prompt_active, 1u);
    CHECK_EQ_INT(s_snap.slots[0].snoozed, 0u);

    // 再稍后到 08:20 提示（第 3 次），再稍后到 08:30 提示（第 4 次）
    CHECK_EQ_INT(med_service_apply_action(&snooze), 0);
    set_clock(2026, 12, 16, 8, 20, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 3);
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 3u);
    CHECK_EQ_INT(med_service_apply_action(&snooze), 0);
    set_clock(2026, 12, 16, 8, 30, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 4);
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 4u);
    // 已达 4 次上限：稍后禁用
    CHECK(med_service_apply_action(&snooze) < 0);
    CHECK_EQ_INT(s_snap.slots[0].snoozed, 0u);
}

static void test_snooze_boundary_grace(void)
{
    setup();
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    const med_action_t snooze = {
        .kind = MED_ACTION_SNOOZE, .slot_index = 0, .item_index = MED_ACTION_ITEM_ALL,
    };
    set_clock(2026, 12, 16, 8, 0, 0);
    med_service_tick(); // prompt 1
    // 08:50 + 10min = 09:00 == due+60min：边界仍可稍后
    set_clock(2026, 12, 16, 8, 50, 0);
    med_service_tick(); // prompt at 08:50 (5th? prompt cadence was 8:10,8:20,8:30,8:40? At 8:50 prompt_count=4 already)
    // 此时 prompt_count=4，稍后已被上限禁用（无需再测 08:51 边界）；换新会话验证 8:50 前的边界
    setup();
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    set_clock(2026, 12, 16, 8, 0, 0);
    med_service_tick(); // prompt_count=1
    set_clock(2026, 12, 16, 8, 39, 0);
    med_service_tick(); // prompt at 8:30? We jumped: med_rem_step sees due passed, prompt_count=1, next_prompt=8:10 → fires once, count=2, next=floor(now+10=8:49) vs cadence 8:20 → 8:49
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 2u);
    // 08:50:00 时 now+10=09:00 <= due+60=09:00 允许（若 prompt_count<4）
    set_clock(2026, 12, 16, 8, 50, 0);
    med_service_tick(); // fires prompt count=3 at 08:50 (>=8:49)
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 3u);
    CHECK_EQ_INT(med_service_apply_action(&snooze), 0); // 8:50+10 <= 9:00 ok
    // 稍后到 09:00 已到宽限：miss 而非提示
    set_clock(2026, 12, 16, 9, 0, 0);
    med_service_tick();
    CHECK_EQ_INT(s_snap.buffered_count, 2u);
    CHECK_EQ_INT(s_snap.slots[0].items[0].status, MED_STATUS_MISSED);
}

static void test_device_actions_and_amend(void)
{
    setup();
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    const med_action_t all_taken = {
        .kind = MED_ACTION_TAKEN, .slot_index = 0, .item_index = MED_ACTION_ITEM_ALL,
    };
    const med_action_t item1_skip = {
        .kind = MED_ACTION_SKIPPED, .slot_index = 0, .item_index = 1,
    };
    const med_action_t item1_skip_again = item1_skip;

    // 未到时间：拒绝新打卡
    set_clock(2026, 12, 16, 7, 59, 0);
    med_service_tick();
    CHECK(med_service_apply_action(&all_taken) < 0);
    CHECK(med_service_apply_action(&item1_skip) < 0);
    CHECK_EQ_INT(s_snap.max_seq, 0u);

    // 到点整时段打卡：作用于全部未终态项
    set_clock(2026, 12, 16, 8, 0, 0);
    med_service_tick();
    CHECK_EQ_INT(med_service_apply_action(&all_taken), 0);
    CHECK_EQ_INT(s_snap.max_seq, 2u);
    CHECK_EQ_INT(s_snap.slots[0].agg, 1u); // MED_AGG_TAKEN
    CHECK_EQ_INT(s_snap.slots[0].final_count, 2u);
    CHECK_EQ_INT(s_snap.slots[0].items[0].status, MED_STATUS_TAKEN);
    CHECK_EQ_INT(s_snap.slots[0].items[1].status, MED_STATUS_TAKEN);
    CHECK_EQ_INT(s_snap.prompt_active, 0u);
    const uint32_t seq_after = s_snap.max_seq;
    // 重复整时段打卡：无变化
    CHECK_EQ_INT(med_service_apply_action(&all_taken), 0);
    CHECK_EQ_INT(get_status().max_seq, seq_after);

    // 单项回改：revision+1、保留 eventId、origin=device、auto=false
    set_clock(2026, 12, 16, 8, 6, 0);
    med_service_tick();
    CHECK_EQ_INT(med_service_apply_action(&item1_skip), 0);
    CHECK_EQ_INT(get_status().max_seq, seq_after + 1u);
    CHECK_EQ_INT(s_snap.slots[0].items[1].status, MED_STATUS_SKIPPED);
    CHECK_EQ_INT(s_snap.slots[0].agg, 5u); // 部分记录（taken+skipped 混合 n/m）
    CHECK(send_cmd(BUZZ_TYPE_MED_EVENTS_REQ, "{\"sinceSeq\":0,\"limit\":12}") > 0);
    expect_resp("\"status\":\"skipped\"");
    expect_resp("\"revision\":2");
    expect_resp("\"origin\":\"device\"");
    expect_resp("\"auto\":false");

    // 重复点击同一终态：不产生新 revision / seq
    CHECK_EQ_INT(med_service_apply_action(&item1_skip_again), 0);
    CHECK_EQ_INT(get_status().max_seq, seq_after + 1u);

    // 停用计划：已有事件的回改允许，新打卡拒绝
    CHECK_EQ_INT(apply_plan(2, "08:00", false, 127), 0);
    const med_action_t item0_skip = {
        .kind = MED_ACTION_SKIPPED, .slot_index = 0, .item_index = 0,
    };
    CHECK_EQ_INT(med_service_apply_action(&item0_skip), 0); // 回改已有事件
    CHECK(med_service_apply_action(&all_taken) < 0);        // 无未终态项/停用：整时段拒绝
    CHECK_EQ_INT(s_snap.slots[0].flags & MED_SNAP_SLOT_DISABLED, MED_SNAP_SLOT_DISABLED);
}

static void test_time_guard_and_time_set(void)
{
    setup();
    const int64_t trusted = local_ms(2026, 12, 16, 8, 0, 0);
    s_last_trusted = trusted;
    set_clock(2026, 12, 16, 7, 0, 0); // RTC 早于可信时刻 → 启动回退可疑
    med_service_init(&s_io, NULL, &s_hooks);
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    med_service_tick();
    CHECK_EQ_INT(s_snap.time_suspect, 1u);
    CHECK_EQ_INT(s_snap.time_valid, 1u);
    CHECK(send_cmd(BUZZ_TYPE_MED_STATE_REQ, NULL) > 0);
    expect_resp("\"timeValid\":true");
    expect_resp("\"timeSuspect\":true");

    // 可疑期间：不提示、不写 missed、动作/写命令拒绝
    set_clock(2026, 12, 16, 8, 0, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 0);
    CHECK_EQ_INT(s_snap.buffered_count, 0u);
    med_action_t taken = { .kind = MED_ACTION_TAKEN, .slot_index = 0,
                           .item_index = MED_ACTION_ITEM_ALL };
    CHECK_EQ_INT(med_service_apply_action(&taken), -2);
    // 结构合法的 Studio PUT 在时间可疑时回 4603 time_untrusted
    const char *put_time =
        "{\"events\":[{\"eventId\":\"cccccccccccccccccccccccccccccccc\","
        "\"slotId\":\"0123456789abcdef0123456789abcdef\","
        "\"itemId\":\"fedcba9876543210fedcba9876543210\",\"localDate\":\"2026-12-16\","
        "\"status\":\"taken\",\"auto\":false,\"revision\":1,"
        "\"updatedAtEpochMs\":1797370000000,\"updatedUtcOffsetMin\":480,"
        "\"origin\":\"studio\"}]}";
    CHECK(send_cmd(BUZZ_TYPE_MED_EVENT_PUT_REQ, put_time) > 0);
    expect_resp("\"code\":4603");
    expect_resp("\"message\":\"time_untrusted\"");

    // TIME_SET 成功：清除可疑、更新 lastTrusted、重推当前本地日
    const rtc_datetime_t local = s_clock.local;
    med_service_notify_time_set(local_ms(2026, 12, 16, 8, 0, 0), &local, 480);
    CHECK_EQ_INT(s_snap.time_suspect, 0u);
    CHECK_EQ_INT(s_last_trusted, local_ms(2026, 12, 16, 8, 0, 0));
    CHECK(s_trusted_sets >= 1);
    CHECK(s_beep_count >= 1); // 宽限内重新推导出提醒（不补播历史提示；本次为当前到点）
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 1u);

    // 运行中跳变超过 10 分钟（RTC 前进 20 分钟、uptime 仅 1 秒）→ 可疑
    const int64_t prev_uptime = s_clock.uptime_ms;
    set_clock(2026, 12, 16, 8, 20, 0);
    s_clock.uptime_ms = prev_uptime + 1000;
    med_service_tick();
    CHECK_EQ_INT(s_snap.time_suspect, 1u);
    CHECK_EQ_INT(s_beep_count, 1); // 不新增提示
    // 小步前进（RTC Δ=uptime Δ=10min）不误报
    setup();
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    set_clock(2026, 12, 16, 8, 0, 0);
    med_service_tick();
    set_clock(2026, 12, 16, 8, 10, 0);
    med_service_tick();
    CHECK_EQ_INT(s_snap.time_suspect, 0u);

    // 时间无效（未对时 / RTC 无效）：不提示，动作拒绝
    setup();
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    set_clock(2026, 12, 16, 8, 0, 0);
    s_clock.time_synced = false;
    med_service_tick();
    CHECK_EQ_INT(s_snap.time_valid, 0u);
    CHECK_EQ_INT(s_beep_count, 0);
    CHECK_EQ_INT(med_service_apply_action(&taken), -2);
    CHECK(send_cmd(BUZZ_TYPE_MED_STATE_REQ, NULL) > 0);
    expect_resp("\"timeValid\":false");
    expect_resp("\"localDate\":\"\"");
    s_clock.time_synced = true;
    s_clock.rtc_valid = false;
    med_service_tick();
    CHECK_EQ_INT(s_snap.time_valid, 0u);
}

static void test_last_trusted_periodic_persist(void)
{
    setup();
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    set_clock(2026, 12, 16, 7, 0, 0);
    med_service_tick(); // last_trusted=0 → 首次可信即持久化
    CHECK_EQ_INT(s_last_trusted, local_ms(2026, 12, 16, 7, 0, 0));
    CHECK_EQ_INT(s_trusted_sets, 1);
    set_clock(2026, 12, 16, 7, 30, 0);
    med_service_tick();
    CHECK_EQ_INT(s_trusted_sets, 1); // 未满 1h 不写
    // 录音中即使满 1h 也不写 NVS
    s_rec_busy = true;
    set_clock(2026, 12, 16, 8, 0, 0);
    med_service_tick();
    CHECK_EQ_INT(s_trusted_sets, 1);
    s_rec_busy = false;
    set_clock(2026, 12, 16, 8, 1, 0);
    med_service_tick();
    CHECK_EQ_INT(s_trusted_sets, 2);
    CHECK_EQ_INT(s_last_trusted, local_ms(2026, 12, 16, 8, 1, 0));
}

static void test_ota_busy_and_ble_commands(void)
{
    setup();
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    set_clock(2026, 12, 16, 8, 0, 0);

    // OTA 接收/校验中：写命令 4009 busy；读命令正常
    s_fw_busy = true;
    char req[1200];
    plan_json(req, sizeof(req), 2, "08:00", true, 127);
    CHECK(send_cmd(BUZZ_TYPE_MED_PLAN_SET_REQ, req) > 0);
    expect_resp("\"code\":4009");
    expect_resp("\"message\":\"busy\"");
    CHECK(send_cmd(BUZZ_TYPE_MED_STATE_REQ, NULL) > 0);
    expect_resp("\"status\":\"ok\"");
    CHECK(send_cmd(BUZZ_TYPE_MED_PLAN_GET_REQ, NULL) > 0);
    expect_resp("\"planVersion\":1");
    CHECK(send_cmd(BUZZ_TYPE_MED_EVENTS_ACK_REQ, "{\"throughSeq\":1}") > 0);
    expect_resp("\"code\":4009");
    s_fw_busy = false;
    CHECK(send_cmd(BUZZ_TYPE_MED_PLAN_SET_REQ, req) > 0);
    expect_resp("\"status\":\"ok\"");
    expect_resp("\"planVersion\":2");

    // Studio 事件 PUT：时间有效 → 写入并分配 seq；未来日期 4603
    const char *put_ok =
        "{\"events\":[{\"eventId\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\","
        "\"slotId\":\"0123456789abcdef0123456789abcdef\","
        "\"itemId\":\"fedcba9876543210fedcba9876543210\",\"localDate\":\"2026-12-16\","
        "\"status\":\"taken\",\"auto\":false,\"revision\":1,"
        "\"updatedAtEpochMs\":1797370000000,\"updatedUtcOffsetMin\":480,"
        "\"origin\":\"studio\"}]}";
    // 注意：slot 已因版本 2 停用? 版本2仍 enabled true
    CHECK(send_cmd(BUZZ_TYPE_MED_EVENT_PUT_REQ, put_ok) > 0);
    expect_resp("\"status\":\"ok\"");
    expect_resp("\"seq\":1");
    expect_resp("\"maxSeq\":1");
    const char *put_future =
        "{\"events\":[{\"eventId\":\"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\","
        "\"slotId\":\"0123456789abcdef0123456789abcdef\","
        "\"itemId\":\"fedcba9876543210fedcba9876543210\",\"localDate\":\"2026-12-17\","
        "\"status\":\"taken\",\"auto\":false,\"revision\":1,"
        "\"updatedAtEpochMs\":1797370000000,\"updatedUtcOffsetMin\":480,"
        "\"origin\":\"studio\"}]}";
    CHECK(send_cmd(BUZZ_TYPE_MED_EVENT_PUT_REQ, put_future) > 0);
    expect_resp("\"code\":4603");
    expect_resp("\"message\":\"future_date\"");

    // ACK 与事件分页
    CHECK(send_cmd(BUZZ_TYPE_MED_EVENTS_ACK_REQ, "{\"throughSeq\":1}") > 0);
    expect_resp("\"ackedSeq\":1");
    CHECK(send_cmd(BUZZ_TYPE_MED_EVENTS_REQ, "{\"sinceSeq\":0,\"limit\":12}") > 0);
    expect_resp("\"nextSinceSeq\":1");
    expect_resp("\"maxSeq\":1");

    // 时间无效时 PUT 拒绝 time_untrusted
    s_clock.rtc_valid = false;
    CHECK(send_cmd(BUZZ_TYPE_MED_EVENT_PUT_REQ, put_ok) > 0);
    expect_resp("\"code\":4603");
    expect_resp("\"message\":\"time_untrusted\"");
}

static void test_deferred_persistence_recording(void)
{
    setup();
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    set_clock(2026, 12, 16, 8, 0, 0);
    const int saves_idle = s_mem.save_count;
    s_rec_busy = true;

    med_service_tick(); // 录音中到点：提示静默（不播提示音），rem 更新延迟落盘
    CHECK_EQ_INT(s_beep_count, 0);
    CHECK_EQ_INT(s_snap.prompt_active, 1u);
    CHECK_EQ_INT(s_snap.recording, 1u);
    CHECK_EQ_INT(s_mem.save_count, saves_idle);

    med_action_t snooze = { .kind = MED_ACTION_SNOOZE, .slot_index = 0,
                            .item_index = MED_ACTION_ITEM_ALL };
    CHECK_EQ_INT(med_service_apply_action(&snooze), 0);
    CHECK_EQ_INT(s_snap.unsaved_count, 1u);
    CHECK_EQ_INT(s_mem.save_count, saves_idle);
    CHECK(send_cmd(BUZZ_TYPE_MED_STATE_REQ, NULL) > 0);
    expect_resp("\"unsavedCount\":1");
    expect_resp("\"unsavedCount\":1"); // 响应中可见未落盘

    // 稍后到点（08:10）仍录音：静默提示，仍不写 NVS
    set_clock(2026, 12, 16, 8, 10, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 0);
    CHECK_EQ_INT(s_mem.save_count, saves_idle);

    // 录音中打卡：只改内存，unsaved 增加 2（两个 item）
    med_action_t taken = { .kind = MED_ACTION_TAKEN, .slot_index = 0,
                           .item_index = MED_ACTION_ITEM_ALL };
    CHECK_EQ_INT(med_service_apply_action(&taken), 0);
    CHECK_EQ_INT(s_snap.unsaved_count, 3u);
    CHECK_EQ_INT(s_mem.save_count, saves_idle);
    CHECK_EQ_INT(s_snap.slots[0].agg, 1u);

    // 停止录音 → tick 补写：底层 save 被调用，unsaved 归零
    s_rec_busy = false;
    med_service_tick();
    CHECK(s_mem.save_count > saves_idle);
    CHECK_EQ_INT(s_snap.unsaved_count, 0u);
    CHECK_EQ_INT(s_snap.recording, 0u);
    CHECK_EQ_INT(s_snap.max_seq, 2u);

    // 重启（同一存储）：记录仍在且已落盘
    med_service_init(&s_io, NULL, &s_hooks);
    const med_service_status_t st = get_status();
    CHECK_EQ_INT(st.buffered_count, 2u);
    CHECK_EQ_INT(st.max_seq, 2u);
    CHECK_EQ_INT(st.unsaved_count, 0u);
    CHECK(send_cmd(BUZZ_TYPE_MED_EVENTS_REQ, "{\"sinceSeq\":0,\"limit\":12}") > 0);
    expect_resp("\"status\":\"taken\"");
    expect_resp("\"origin\":\"device\"");

    // 补写失败：保留 pending 与 unsaved，恢复后重试成功
    setup();
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    set_clock(2026, 12, 16, 8, 0, 0);
    s_rec_busy = true;
    med_service_tick();
    CHECK_EQ_INT(med_service_apply_action(&taken), 0);
    CHECK_EQ_INT(s_snap.unsaved_count, 2u);
    s_rec_busy = false;
    s_mem.fail_save = true;
    med_service_tick(); // flush 失败：unsaved 保留
    CHECK_EQ_INT(s_snap.unsaved_count, 2u);
    s_mem.fail_save = false;
    med_service_tick();
    CHECK_EQ_INT(s_snap.unsaved_count, 0u);
    CHECK_EQ_INT(s_snap.max_seq, 2u);
    CHECK(mem_find("d20261216") != NULL);
}

static void test_recording_transition_alert_pending_and_mute(void)
{
    setup();
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    set_clock(2026, 12, 16, 8, 0, 0);
    s_rec_busy = true;
    med_service_tick(); // 录音中到点：静默但记为已提示
    CHECK_EQ_INT(s_beep_count, 0);
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 1u);
    CHECK_EQ_INT(s_snap.alert_pending, 0u);

    // 录音停止：置一次性待处理提醒标志（不播提示音）
    s_rec_busy = false;
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 0);
    CHECK_EQ_INT(s_snap.alert_pending, 1u);
    med_service_clear_alert_pending();
    CHECK_EQ_INT(s_snap.alert_pending, 0u);
    // 停止后的下一拍不重复置位/不播提示音
    med_service_tick();
    CHECK_EQ_INT(s_snap.alert_pending, 0u);
    CHECK_EQ_INT(s_beep_count, 0);

    // 空闲时下一次重提（T+20）正常响铃一次
    set_clock(2026, 12, 16, 8, 20, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 1);
}

static void test_cross_midnight_carry_and_new_day_rem(void)
{
    setup();
    CHECK_EQ_INT(apply_plan(1, "23:50", true, 127), 0);
    set_clock(2026, 12, 16, 23, 50, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 1);
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 1u);

    // 跨午夜：前一日 occurrence 宽限到 00:50，不重置提示计数；今日新 occurrence 未到点
    set_clock(2026, 12, 17, 0, 0, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 2); // 旧 occurrence 到点重提（23:50+10min=00:00）
    CHECK_EQ_INT(s_snap.prompt_active, 1u);
    CHECK_EQ_INT(s_snap.buffered_count, 0u);
    CHECK((s_snap.slots[0].flags & MED_SNAP_SLOT_CROSS_DAY) != 0u);
    CHECK(strcmp(s_snap.slots[0].date_label, "12-16") == 0);
    CHECK_EQ_INT(s_snap.slots[0].prompt_count, 2u);

    // 00:10 第三次、00:20 第四次、00:30 已到上限不响
    set_clock(2026, 12, 17, 0, 10, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 3);
    set_clock(2026, 12, 17, 0, 20, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 4);
    set_clock(2026, 12, 17, 0, 30, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 4);

    // 00:50 达宽限：missed 归属前一日，updatedAt = 次日 00:50（due+60min）
    set_clock(2026, 12, 17, 0, 50, 0);
    med_service_tick();
    CHECK_EQ_INT(s_snap.buffered_count, 2u);
    CHECK_EQ_INT(s_snap.today_count, 0u); // 今日尚无事件
    CHECK(send_cmd(BUZZ_TYPE_MED_EVENTS_REQ, "{\"sinceSeq\":0,\"limit\":12}") > 0);
    expect_resp("\"localDate\":\"2026-12-16\"");
    expect_resp("\"status\":\"missed\"");
    expect_resp("\"auto\":true");
    CHECK_EQ_INT(s_snap.prompt_active, 0u);

    // 当日 23:50：今日新 occurrence 从 0 开始提示（不被旧日计数污染）
    set_clock(2026, 12, 17, 23, 50, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 5);
    CHECK_EQ_INT(s_snap.buffered_count, 2u);
    // 今日记录本地日期为 2026-12-17
    med_service_tick();
    CHECK_EQ_INT(get_status().buffered_count, 2u);
}

static void test_restart_next_day_rem_pruned(void)
{
    setup();
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    set_clock(2026, 12, 16, 8, 0, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 1);
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 1u);

    // 次日重启（同一存储）：昨日未完成的 promptCount 不得污染今日首次提示
    set_clock(2026, 12, 17, 7, 0, 0);
    s_beep_count = 0;
    s_last_trusted = 0;
    med_service_init(&s_io, NULL, &s_hooks);
    med_service_tick();
    const med_service_status_t st = get_status();
    CHECK_EQ_INT(st.rem_count, 1u);
    CHECK_EQ_INT(st.rem[0].prompt_count, 0u);
    set_clock(2026, 12, 17, 8, 0, 0);
    med_service_tick();
    CHECK_EQ_INT(s_beep_count, 1);
    CHECK_EQ_INT(get_status().rem[0].prompt_count, 1u);
    CHECK_EQ_INT(s_snap.buffered_count, 0u); // 昨日未写 missed（重启边界，按新日重推）
}

static void test_removed_rows_plan_flag_and_ids_action(void)
{
    setup();
    CHECK_EQ_INT(apply_plan(1, "08:00", true, 127), 0);
    set_clock(2026, 12, 16, 8, 0, 0);
    // 计划更新标记（publish after MED_PLAN_SET）
    CHECK_EQ_INT(apply_plan(2, "09:00", true, 127), 0);
    CHECK((s_snap.flags & MED_SNAP_FLAG_PLAN_UPDATED) != 0u);
    // 未在计划中的 slot/item 事件 → 已移除补充行；pending_sync_count 统计未 ACK 事件
    const char *put_removed =
        "{\"events\":[{\"eventId\":\"dddddddddddddddddddddddddddddddd\","
        "\"slotId\":\"22222222222222222222222222222222\","
        "\"itemId\":\"33333333333333333333333333333333\",\"localDate\":\"2026-12-16\","
        "\"status\":\"taken\",\"auto\":false,\"revision\":1,"
        "\"updatedAtEpochMs\":1797370000000,\"updatedUtcOffsetMin\":480,"
        "\"origin\":\"studio\"}]}";
    CHECK(send_cmd(BUZZ_TYPE_MED_EVENT_PUT_REQ, put_removed) > 0);
    expect_resp("\"status\":\"ok\"");
    CHECK_EQ_INT(s_snap.removed_count, 1u);
    CHECK(memcmp(s_snap.removed[0].slot_id, "\x22\x22\x22\x22\x22\x22\x22\x22\x22\x22\x22\x22\x22\x22\x22\x22", 16) == 0);
    CHECK_EQ_INT(s_snap.removed[0].status, MED_STATUS_TAKEN);
    CHECK_EQ_INT(s_snap.pending_sync_count, 1u);
    // 已移除项回改：FLAG_IDS + slot/item id
    med_action_t act;
    memset(&act, 0, sizeof(act));
    act.kind = (uint8_t)MED_ACTION_SKIPPED;
    act.flags = MED_ACTION_FLAG_IDS;
    memset(act.slot_id, 0x22, MED_ID_BYTES);
    memset(act.item_id, 0x33, MED_ID_BYTES);
    CHECK_EQ_INT(med_service_apply_action(&act), 0);
    CHECK_EQ_INT(s_snap.removed[0].status, MED_STATUS_SKIPPED);
    CHECK_EQ_INT(s_snap.pending_sync_count, 1u); // 同一逻辑键更新仍为 1 条待同步
    // ACK 后待同步清零
    CHECK(send_cmd(BUZZ_TYPE_MED_EVENTS_ACK_REQ, "{\"throughSeq\":2}") > 0);
    expect_resp("\"ackedSeq\":2");
    CHECK_EQ_INT(s_snap.pending_sync_count, 0u);
    // 已移除项无事件的新打卡拒绝
    med_action_t act_unknown = act;
    memset(act_unknown.item_id, 0x44, MED_ID_BYTES);
    CHECK(med_service_apply_action(&act_unknown) < 0);
}

static void test_diag_copy_snapshot_readonly(void)
{
    med_service_diag_copy_snapshot(NULL);
    setup();
    med_service_diag_snapshot_t empty_snap;
    memset(&empty_snap, 0x5A, sizeof(empty_snap));
    med_service_diag_copy_snapshot(&empty_snap);
    CHECK(empty_snap.inited);
    CHECK_EQ_INT(empty_snap.event_count, 0u);

    CHECK_EQ_INT(apply_plan(7, "08:00", true, 127), 0);
    set_clock(2026, 12, 16, 8, 0, 0);
    med_service_tick();
    med_action_t act;
    memset(&act, 0, sizeof(act));
    act.kind = (uint8_t)MED_ACTION_TAKEN;
    act.slot_index = 0u;
    act.item_index = 0u;
    CHECK_EQ_INT(med_service_apply_action(&act), 0);

    const med_service_status_t before = get_status();
    med_service_diag_snapshot_t snap;
    med_service_diag_copy_snapshot(&snap);
    const med_service_status_t after = get_status();

    CHECK(snap.inited);
    CHECK_EQ_INT(snap.plan.plan_version, 7u);
    CHECK(snap.plan.slot_count >= 1u);
    CHECK(strcmp(snap.local_date, "2026-12-16") == 0);
    CHECK(snap.time_valid);
    CHECK_EQ_INT(snap.meta.store_epoch, before.store_epoch);
    CHECK_EQ_INT(snap.meta.next_seq, after.max_seq + 1u);
    CHECK_EQ_INT(snap.event_count, before.buffered_count);
    CHECK(snap.event_count > 0u);
    CHECK_EQ_INT(snap.rem_count, before.rem_count);
    CHECK(snap.events[0].seq >= 1u);
    CHECK_EQ_INT(memcmp(snap.events[0].slot_id, before.rem[0].slot_id, MED_ID_BYTES), 0);
    CHECK(s_mem.save_count > 0);
}

int main(void)
{
    RUN_TEST(test_init_state_and_plan_commands);
    RUN_TEST(test_reminder_cadence_max_and_miss);
    RUN_TEST(test_snooze_rules);
    RUN_TEST(test_snooze_boundary_grace);
    RUN_TEST(test_device_actions_and_amend);
    RUN_TEST(test_time_guard_and_time_set);
    RUN_TEST(test_last_trusted_periodic_persist);
    RUN_TEST(test_ota_busy_and_ble_commands);
    RUN_TEST(test_deferred_persistence_recording);
    RUN_TEST(test_recording_transition_alert_pending_and_mute);
    RUN_TEST(test_cross_midnight_carry_and_new_day_rem);
    RUN_TEST(test_restart_next_day_rem_pruned);
    RUN_TEST(test_removed_rows_plan_flag_and_ids_action);
    RUN_TEST(test_diag_copy_snapshot_readonly);
    return test_report();
}
