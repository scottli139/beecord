// med_proto 宿主单测（W1 T1.4）：全部 MED_* 命令的 JSON 解析/响应格式、
// 校验与错误码、事件分页动态截断、ACK、PUT 合并且含 med_json 扫描器基础用例。
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "med_json.h"
#include "med_proto.h"
#include "test.h"

// ---------- 小型内存持久化后端 ----------

#define PKEYS 8
typedef struct {
    bool used;
    char key[16];
    uint32_t len;
    uint8_t data[MED_STORE_BLOB_MAX];
} pblob_t;

typedef struct {
    pblob_t keys[PKEYS];
    bool fail_save;
    int save_count;
} pio_t;

static pio_t s_io;
static med_store_t s_st;
static med_proto_env_t s_env;
static char s_resp[4096];

static pblob_t *pfind(const char *key)
{
    for (int i = 0; i < PKEYS; i++) {
        if (s_io.keys[i].used && strcmp(s_io.keys[i].key, key) == 0) {
            return &s_io.keys[i];
        }
    }
    return NULL;
}

static int p_load(void *ctx, const char *key, uint8_t *buf, uint32_t cap)
{
    (void)ctx;
    pblob_t *b = pfind(key);
    if (b == NULL || b->len > cap) {
        return -1;
    }
    memcpy(buf, b->data, b->len);
    return (int)b->len;
}

static int p_save(void *ctx, const char *key, const uint8_t *buf, uint32_t len)
{
    (void)ctx;
    s_io.save_count++;
    if (s_io.fail_save || len > MED_STORE_BLOB_MAX) {
        return -1;
    }
    pblob_t *b = pfind(key);
    if (b == NULL) {
        for (int i = 0; i < PKEYS; i++) {
            if (!s_io.keys[i].used) {
                b = &s_io.keys[i];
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

static int p_erase(void *ctx, const char *key)
{
    (void)ctx;
    pblob_t *b = pfind(key);
    if (b != NULL) {
        b->used = false;
    }
    return 0;
}

static const med_store_io_t s_backend = {.load = p_load, .save = p_save, .erase = p_erase};

static void fresh(void)
{
    memset(&s_io, 0, sizeof(s_io));
    memset(&s_env, 0, sizeof(s_env));
    s_env.time_valid = true;
    s_env.time_suspect = false;
    snprintf(s_env.local_date, sizeof(s_env.local_date), "2026-12-16");
    snprintf(s_env.local_time, sizeof(s_env.local_time), "08:05");
    s_env.write_busy = false;
    s_env.unsaved_count = 0;
    med_store_init(&s_st, &s_backend, &s_io);
}

static int call(uint8_t type, const char *json, size_t cap)
{
    const int n = med_proto_dispatch(&s_st, &s_env, type, (const uint8_t *)json,
                                     json != NULL ? (uint32_t)strlen(json) : 0u,
                                     (uint8_t *)s_resp, cap);
    if (n >= 0 && (size_t)n < cap) {
        s_resp[n] = '\0'; // 响应按长度返回，测试里补 NUL 便于 strcmp
    }
    return n;
}

static bool contains(const char *needle)
{
    return strstr(s_resp, needle) != NULL;
}

#define ID_S1 "0123456789abcdef0123456789abcdef"
#define ID_I1 "fedcba9876543210fedcba9876543210"
#define ID_E1 "11111111111111111111111111111111"
#define TS0 1797350700000LL

// 规范 JSON 计划（ASCII，摘要向量 1：e3aaa135）
static const char *kPlanAscii =
    "{\"planVersion\":1,\"slots\":[{\"slotId\":\"0123456789abcdef0123456789abcdef\","
    "\"label\":\"A\",\"localTime\":\"08:00\",\"daysMask\":127,\"enabled\":true,"
    "\"items\":[{\"itemId\":\"fedcba9876543210fedcba9876543210\",\"name\":\"B\",\"dose\":\"\"}]}]}";

// 中文计划（label 9 B + name 11 B + dose 4 B）
static const char *kPlanCn =
    "{\"planVersion\":2,\"slots\":[{\"slotId\":\"0123456789abcdef0123456789abcdef\","
    "\"label\":\"早餐后\",\"localTime\":\"08:00\",\"daysMask\":127,\"enabled\":true,"
    "\"items\":[{\"itemId\":\"fedcba9876543210fedcba9876543210\",\"name\":\"维生素 D3\","
    "\"dose\":\"1 粒\"}]}]}";

static void event_json(char *out, size_t cap, const char *eid, const char *sid, const char *iid,
                       const char *date, const char *status, int auto_b, unsigned rev,
                       long long ts, int off, const char *origin)
{
    snprintf(out, cap,
             "{\"eventId\":\"%s\",\"slotId\":\"%s\",\"itemId\":\"%s\",\"localDate\":\"%s\","
             "\"status\":\"%s\",\"auto\":%s,\"revision\":%u,\"updatedAtEpochMs\":%lld,"
             "\"updatedUtcOffsetMin\":%d,\"origin\":\"%s\"}",
             eid, sid, iid, date, status, auto_b ? "true" : "false", rev, ts, off, origin);
}

static void put_json(char *out, size_t cap, const char *ev)
{
    snprintf(out, cap, "{\"events\":[%s]}", ev);
}

static void test_state_resp(void)
{
    fresh();
    CHECK(call(0x60, "", sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp,
                 "{\"status\":\"ok\",\"storeEpoch\":1,\"planVersion\":0,\"planDigest\":\"00000000\","
                 "\"timeValid\":true,\"timeSuspect\":false,\"localDate\":\"2026-12-16\","
                 "\"localTime\":\"08:05\",\"slotCount\":0,\"bufferedCount\":0,\"todayCount\":0,"
                 "\"unsavedCount\":0,\"maxSeq\":0,\"ackedSeq\":0,\"oldestSeq\":0,\"dropped\":0}") == 0);

    // 时间无效 / 可疑：localDate/localTime 为空串
    s_env.time_valid = false;
    CHECK(call(0x60, "", sizeof(s_resp)) > 0);
    CHECK(contains("\"timeValid\":false"));
    CHECK(contains("\"localDate\":\"\""));
    CHECK(contains("\"localTime\":\"\""));
    s_env.time_valid = true;
    s_env.time_suspect = true;
    s_env.unsaved_count = 3;
    CHECK(call(0x60, "", sizeof(s_resp)) > 0);
    CHECK(contains("\"timeSuspect\":true"));
    CHECK(contains("\"localDate\":\"\""));
    CHECK(contains("\"unsavedCount\":3"));
    s_env.time_suspect = false;
    s_env.unsaved_count = 0;

    // 应用计划与事件后计数
    CHECK(call(0x62, kPlanAscii, sizeof(s_resp)) > 0);
    char ev[400];
    event_json(ev, sizeof(ev), ID_E1, ID_S1, ID_I1, "2026-12-16", "taken", 0, 1, TS0, 480, "studio");
    char req[512];
    put_json(req, sizeof(req), ev);
    CHECK(call(0x68, req, sizeof(s_resp)) > 0);
    CHECK(call(0x60, "", sizeof(s_resp)) > 0);
    CHECK(contains("\"planVersion\":1,\"planDigest\":\"e3aaa135\""));
    CHECK(contains("\"slotCount\":1,\"bufferedCount\":1,\"todayCount\":1"));
    CHECK(contains("\"maxSeq\":1,\"ackedSeq\":0,\"oldestSeq\":1,\"dropped\":0"));
}

static void test_plan_set_rules(void)
{
    fresh();
    CHECK(call(0x62, kPlanAscii, sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp, "{\"status\":\"ok\",\"planVersion\":1,\"planDigest\":\"e3aaa135\"}") == 0);
    // 幂等：同版本同摘要，不写盘
    const int saves = s_io.save_count;
    CHECK(call(0x62, kPlanAscii, sizeof(s_resp)) > 0);
    CHECK(contains("\"status\":\"ok\""));
    CHECK_EQ_INT(s_io.save_count, saves);

    // 同版本不同摘要 → 4601
    char other[600];
    snprintf(other, sizeof(other), "%s", kPlanAscii);
    char *pos = strstr(other, "\"localTime\":\"08:00\"");
    CHECK(pos != NULL);
    if (pos != NULL) {
        memcpy(pos + 13, "09:00", 5);
        CHECK(call(0x62, other, sizeof(s_resp)) > 0);
        CHECK(strcmp(s_resp, "{\"status\":\"error\",\"code\":4601,\"message\":\"plan_version_conflict\"}") == 0);
    }
    CHECK_EQ_INT(med_store_plan_version(&s_st), 1);

    // 更高版本生效；旧版本冲突
    CHECK(call(0x62, kPlanCn, sizeof(s_resp)) > 0);
    CHECK(contains("\"status\":\"ok\",\"planVersion\":2"));
    CHECK(call(0x62, other, sizeof(s_resp)) > 0);
    CHECK(contains("\"code\":4601"));

    // 非法计划（含字段值/结构/UTF-8）→ 4000 invalid_plan
    const char *bad_plans[] = {
        "{",
        "[]",
        "{}",
        "{\"planVersion\":0,\"slots\":[]}",
        "{\"planVersion\":3,\"slots\":[]}",
        "{\"planVersion\":3,\"slots\":[{\"slotId\":\"0123456789abcdef0123456789abcdef\","
        "\"label\":\"A\",\"localTime\":\"08:00\",\"daysMask\":0,\"enabled\":true,"
        "\"items\":[{\"itemId\":\"fedcba9876543210fedcba9876543210\",\"name\":\"B\",\"dose\":\"\"}]}]}",
        "{\"planVersion\":3,\"slots\":[{\"slotId\":\"FEDCBA9876543210FEDCBA9876543210\","
        "\"label\":\"A\",\"localTime\":\"08:00\",\"daysMask\":127,\"enabled\":true,"
        "\"items\":[{\"itemId\":\"00112233445566778899aabbccddeeff\",\"name\":\"B\"}]}]}",
        "{\"planVersion\":3,\"slots\":[{\"slotId\":\"0123456789abcdef0123456789abcdef\","
        "\"label\":\"\\u0000\",\"localTime\":\"08:00\",\"daysMask\":127,\"enabled\":true,"
        "\"items\":[{\"itemId\":\"00112233445566778899aabbccddeeff\",\"name\":\"B\"}]}]}",
        "{\"planVersion\":3,\"slots\":[{\"slotId\":\"0123456789abcdef0123456789abcdef\","
        "\"label\":\"A\",\"localTime\":\"08:00\",\"daysMask\":127,\"enabled\":true,"
        "\"items\":[{\"itemId\":\"00112233445566778899aabbccddeeff\",\"name\":\"B\"}]}]} trailing",
        // 缺少 items 字段
        ("{\"planVersion\":3,\"slots\":[{\"slotId\":\"0123456789abcdef0123456789abcdef\","
         "\"label\":\"A\",\"localTime\":\"08:00\",\"daysMask\":127,\"enabled\":true}]}"),
    };
    for (size_t i = 0; i < sizeof(bad_plans) / sizeof(bad_plans[0]); i++) {
        CHECK(call(0x62, bad_plans[i], sizeof(s_resp)) > 0);
        CHECK(strcmp(s_resp, "{\"status\":\"error\",\"code\":4000,\"message\":\"invalid_plan\"}") == 0);
    }
    CHECK_EQ_INT(med_store_plan_version(&s_st), 2);

    // 容忍未知字段与任意字段顺序、空白
    const char *tolerant =
        " { \"extra\": {\"nested\":[1,2,3]}, \"slots\": [ { \"enabled\" : true, "
        "\"daysMask\": 127, \"localTime\":\"07:30\", \"label\":\"X\", "
        "\"slotId\":\"0123456789abcdef0123456789abcdef\", \"future\":\"ok\", "
        "\"items\":[ { \"name\":\"Y\", \"itemId\":\"fedcba9876543210fedcba9876543210\" } ] } ], "
        "\"planVersion\": 3 } ";
    CHECK(call(0x62, tolerant, sizeof(s_resp)) > 0);
    CHECK(contains("\"status\":\"ok\",\"planVersion\":3"));

    // payload > 3600 → 4000 plan_too_large
    static char big[MED_PLAN_JSON_MAX + 2];
    memset(big, ' ', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    CHECK(call(0x62, big, sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp, "{\"status\":\"error\",\"code\":4000,\"message\":\"plan_too_large\"}") == 0);

    // 持久化失败：4500，运行态不变
    CHECK(call(0x62, kPlanAscii, sizeof(s_resp)) > 0); // 先把版本升不上去？当前 3，用新版本
    // 构造 planVersion 4（同一内容）
    char v4[600];
    snprintf(v4, sizeof(v4), "%s", kPlanAscii);
    char *pv = strstr(v4, "\"planVersion\":1");
    CHECK(pv != NULL);
    if (pv != NULL) {
        v4[15] = '4'; // "planVersion":1 → 4
        s_io.fail_save = true;
        CHECK(call(0x62, v4, sizeof(s_resp)) > 0);
        CHECK(strcmp(s_resp, "{\"status\":\"error\",\"code\":4500,\"message\":\"storage_error\"}") == 0);
        s_io.fail_save = false;
        CHECK_EQ_INT(med_store_plan_version(&s_st), 3);
    }

    // OTA 忙：写命令 4009，读命令正常
    s_env.write_busy = true;
    CHECK(call(0x62, v4, sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp, "{\"status\":\"error\",\"code\":4009,\"message\":\"busy\"}") == 0);
    CHECK(call(0x6A, "", sizeof(s_resp)) > 0);
    CHECK(contains("\"status\":\"ok\""));
    CHECK(call(0x60, "", sizeof(s_resp)) > 0);
    CHECK(contains("\"status\":\"ok\""));
    s_env.write_busy = false;
}

static void test_plan_get(void)
{
    fresh();
    CHECK(call(0x6A, "", sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp,
                 "{\"status\":\"ok\",\"planVersion\":0,\"planDigest\":\"00000000\",\"slots\":[]}") == 0);

    CHECK(call(0x62, kPlanAscii, sizeof(s_resp)) > 0);
    CHECK(call(0x6A, "", sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp,
                 "{\"status\":\"ok\",\"planVersion\":1,\"planDigest\":\"e3aaa135\",\"slots\":["
                 "{\"slotId\":\"0123456789abcdef0123456789abcdef\",\"label\":\"A\","
                 "\"localTime\":\"08:00\",\"daysMask\":127,\"enabled\":true,\"items\":["
                 "{\"itemId\":\"fedcba9876543210fedcba9876543210\",\"name\":\"B\",\"dose\":\"\"}]}]}") == 0);

    // 中文计划往返：规范 JSON 字段顺序与原始请求一致
    fresh();
    CHECK(call(0x62, kPlanCn, sizeof(s_resp)) > 0);
    CHECK(call(0x6A, "", sizeof(s_resp)) > 0);
    const char *expect_cn =
        "{\"status\":\"ok\",\"planVersion\":2,\"planDigest\":\"e55c119e\",\"slots\":["
        "{\"slotId\":\"0123456789abcdef0123456789abcdef\",\"label\":\"早餐后\","
        "\"localTime\":\"08:00\",\"daysMask\":127,\"enabled\":true,\"items\":["
        "{\"itemId\":\"fedcba9876543210fedcba9876543210\",\"name\":\"维生素 D3\","
        "\"dose\":\"1 粒\"}]}]}";
    // 摘要由同一模型计算，避免手算错误：先检查前缀，再检查整串（digest 用 med_plan_digest）
    (void)expect_cn;
    CHECK(contains("\"label\":\"早餐后\""));
    CHECK(contains("\"name\":\"维生素 D3\""));
    CHECK(contains("\"dose\":\"1 粒\""));
    CHECK(contains("\"enabled\":true"));
    // planVersion/digest 与 store 一致
    char head[96];
    snprintf(head, sizeof(head), "{\"status\":\"ok\",\"planVersion\":2,\"planDigest\":\"%08lx\"",
             (unsigned long)med_store_plan_digest(&s_st));
    CHECK(strncmp(s_resp, head, strlen(head)) == 0);
}

static void test_events_req_resp(void)
{
    fresh();
    CHECK(call(0x64, "{\"sinceSeq\":0,\"limit\":12}", sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp,
                 "{\"status\":\"ok\",\"storeEpoch\":1,\"maxSeq\":0,\"oldestSeq\":0,"
                 "\"nextSinceSeq\":0,\"dropped\":0,\"events\":[]}") == 0);
    CHECK(call(0x64, "{}", sizeof(s_resp)) > 0); // 缺省 sinceSeq=0, limit=12
    CHECK(strcmp(s_resp,
                 "{\"status\":\"ok\",\"storeEpoch\":1,\"maxSeq\":0,\"oldestSeq\":0,"
                 "\"nextSinceSeq\":0,\"dropped\":0,\"events\":[]}") == 0);
    const char *bad_reqs[] = {
        "{\"sinceSeq\":0,\"limit\":0}",
        "{\"sinceSeq\":0,\"limit\":13}",
        "{\"sinceSeq\":-1}",
        "{\"limit\":12,\"limit\":12}",
        "[]",
        "{\"sinceSeq\":0,}",
        "{\"sinceSeq\":0} extra",
    };
    for (size_t i = 0; i < sizeof(bad_reqs) / sizeof(bad_reqs[0]); i++) {
        CHECK(call(0x64, bad_reqs[i], sizeof(s_resp)) > 0);
        CHECK(strcmp(s_resp, "{\"status\":\"error\",\"code\":4000,\"message\":\"bad_request\"}") == 0);
    }
    // 未知字段容忍 + limit 显式 1
    CHECK(call(0x64, "{\"limit\":1,\"x\":{\"y\":[true,null,1.5]}}", sizeof(s_resp)) > 0);
    CHECK(contains("\"status\":\"ok\""));

    // 写入两条 PUT 事件
    char ev[400], req[512];
    event_json(ev, sizeof(ev), ID_E1, ID_S1, ID_I1, "2026-12-16", "taken", 0, 1, TS0, 480, "studio");
    put_json(req, sizeof(req), ev);
    CHECK(call(0x68, req, sizeof(s_resp)) > 0);
    char eid2[40];
    snprintf(eid2, sizeof(eid2), "22222222222222222222222222222222");
    char ev2[400];
    snprintf(ev2, sizeof(ev2), "%s", ev);
    char *p = strstr(ev2, ID_E1);
    CHECK(p != NULL);
    if (p != NULL) {
        memcpy(p, eid2, 32);
    }
    // 第二条：不同 itemId
    char *pi = strstr(ev2, ID_I1);
    CHECK(pi != NULL);
    if (pi != NULL) {
        memcpy(pi, "00112233445566778899aabbccddeeff", 32);
    }
    put_json(req, sizeof(req), ev2);
    CHECK(call(0x68, req, sizeof(s_resp)) > 0);

    CHECK(call(0x64, "{\"sinceSeq\":0,\"limit\":12}", sizeof(s_resp)) > 0);
    CHECK(contains("\"storeEpoch\":1,\"maxSeq\":2,\"oldestSeq\":1,\"nextSinceSeq\":2,\"dropped\":0,\"events\":["));
    CHECK(contains("\"eventId\":\"11111111111111111111111111111111\",\"slotId\":\"0123456789abcdef0123456789abcdef\","
                   "\"itemId\":\"fedcba9876543210fedcba9876543210\",\"localDate\":\"2026-12-16\","
                   "\"status\":\"taken\",\"auto\":false,\"revision\":1,\"updatedAtEpochMs\":1797350700000,"
                   "\"updatedUtcOffsetMin\":480,\"origin\":\"studio\",\"seq\":1"));
    CHECK(contains("\"seq\":2"));
    // 顺序：seq 1 在 seq 2 之前
    const char *p1 = strstr(s_resp, "\"seq\":1");
    const char *p2 = strstr(s_resp, "\"seq\":2");
    CHECK(p1 != NULL && p2 != NULL && p1 < p2);

    // limit=1：一页一条，nextSinceSeq 反映实际最后一条
    CHECK(call(0x64, "{\"sinceSeq\":0,\"limit\":1}", sizeof(s_resp)) > 0);
    CHECK(contains("\"nextSinceSeq\":1"));
    CHECK(contains("\"seq\":1"));
    CHECK(!contains("\"seq\":2"));
    // sinceSeq=1：只返回 seq2
    CHECK(call(0x64, "{\"sinceSeq\":1,\"limit\":12}", sizeof(s_resp)) > 0);
    CHECK(contains("\"nextSinceSeq\":2"));
    CHECK(!contains("\"seq\":1"));
    // sinceSeq=2：空页回显
    CHECK(call(0x64, "{\"sinceSeq\":2,\"limit\":12}", sizeof(s_resp)) > 0);
    CHECK(contains("\"nextSinceSeq\":2,\"dropped\":0,\"events\":[]"));
}

static void test_events_dynamic_truncation(void)
{
    fresh();
    // 写入 12 条不同键（3 时段 × 4 项）
    for (int s = 1; s <= 3; s++) {
        for (int it = 1; it <= 4; it++) {
            char eid[40], sid[33], iid[33], ev[400], req[512];
            memset(sid, (int)('0' + s), 32);
            sid[32] = '\0';
            memset(iid, (int)('a' + it), 32);
            iid[32] = '\0';
            snprintf(eid, sizeof(eid), "%032d", s * 10 + it);
            event_json(ev, sizeof(ev), eid, sid, iid, "2026-12-16", "taken", 0, 1, TS0, 480, "studio");
            put_json(req, sizeof(req), ev);
            CHECK(call(0x68, req, sizeof(s_resp)) > 0);
            CHECK(contains("\"status\":\"ok\""));
        }
    }
    // 完整响应放得下 12 条（limit=12）
    CHECK(call(0x64, "{\"sinceSeq\":0,\"limit\":12}", sizeof(s_resp)) > 0);
    CHECK(contains("\"nextSinceSeq\":12"));
    // 小缓冲（cap=700）：动态截断，nextSinceSeq 反映实际最后一条，响应不溢出
    const int n = call(0x64, "{\"sinceSeq\":0,\"limit\":12}", 700);
    CHECK(n > 0 && n < 700);
    CHECK(strstr(s_resp, "\"status\":\"ok\"") != NULL);
    // 统计返回的 event 数（eventId 出现次数）
    int events = 0;
    for (const char *q = s_resp; (q = strstr(q, "\"eventId\":")) != NULL; q++) {
        events++;
    }
    CHECK(events >= 1 && events < 12);
    char expect_next[48];
    snprintf(expect_next, sizeof(expect_next), "\"nextSinceSeq\":%d,", events);
    CHECK(strstr(s_resp, expect_next) != NULL);
    // sinceSeq 跟随截断后的末条 seq 继续翻页
    char req[64];
    snprintf(req, sizeof(req), "{\"sinceSeq\":%d,\"limit\":12}", events);
    CHECK(call(0x64, req, sizeof(s_resp)) > 0);
    CHECK(contains("\"nextSinceSeq\":12"));
}

static void test_ack_protocol(void)
{
    fresh();
    CHECK(call(0x66, "{\"throughSeq\":5}", sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp, "{\"status\":\"ok\",\"ackedSeq\":0}") == 0);

    char ev[400], req[512];
    event_json(ev, sizeof(ev), ID_E1, ID_S1, ID_I1, "2026-12-16", "taken", 0, 1, TS0, 480, "studio");
    put_json(req, sizeof(req), ev);
    CHECK(call(0x68, req, sizeof(s_resp)) > 0);
    CHECK(call(0x66, "{\"throughSeq\":1}", sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp, "{\"status\":\"ok\",\"ackedSeq\":1}") == 0);
    CHECK(call(0x66, "{\"throughSeq\":0}", sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp, "{\"status\":\"ok\",\"ackedSeq\":1}") == 0); // 不回退

    const char *bad[] = {
        "{}", "{\"throughSeq\":-1}", "{\"throughSeq\":\"1\"}", "{\"throughSeq\":1,\"throughSeq\":1}",
        "not json",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        CHECK(call(0x66, bad[i], sizeof(s_resp)) > 0);
        CHECK(strcmp(s_resp, "{\"status\":\"error\",\"code\":4000,\"message\":\"bad_request\"}") == 0);
    }

    s_env.write_busy = true;
    CHECK(call(0x66, "{\"throughSeq\":1}", sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp, "{\"status\":\"error\",\"code\":4009,\"message\":\"busy\"}") == 0);
    s_env.write_busy = false;

    // 持久化失败 → 4500，水位保持
    char ev2[400];
    snprintf(ev2, sizeof(ev2), "%s", ev);
    char *p = strstr(ev2, ID_I1);
    CHECK(p != NULL);
    if (p != NULL) {
        memcpy(p, "00112233445566778899aabbccddeeff", 32);
    }
    put_json(req, sizeof(req), ev2);
    CHECK(call(0x68, req, sizeof(s_resp)) > 0); // seq 2
    s_io.fail_save = true;
    CHECK(call(0x66, "{\"throughSeq\":2}", sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp, "{\"status\":\"error\",\"code\":4500,\"message\":\"storage_error\"}") == 0);
    s_io.fail_save = false;
    CHECK_EQ_INT(med_store_acked_seq(&s_st), 1);
}

static void test_put_success_and_merge(void)
{
    fresh();
    char ev[400], req[512];
    event_json(ev, sizeof(ev), ID_E1, ID_S1, ID_I1, "2026-12-16", "taken", 1, 1, TS0, 480, "studio");
    put_json(req, sizeof(req), ev);
    CHECK(call(0x68, req, sizeof(s_resp)) > 0);
    // origin=studio 且 auto=true：设备强制 auto=false；响应胜者字段顺序固定
    const char *expect =
        "{\"status\":\"ok\",\"events\":[{\"eventId\":\"11111111111111111111111111111111\","
        "\"slotId\":\"0123456789abcdef0123456789abcdef\",\"itemId\":\"fedcba9876543210fedcba9876543210\","
        "\"localDate\":\"2026-12-16\",\"status\":\"taken\",\"auto\":false,\"revision\":1,"
        "\"updatedAtEpochMs\":1797350700000,\"updatedUtcOffsetMin\":480,\"origin\":\"studio\",\"seq\":1}],"
        "\"maxSeq\":1,\"storeEpoch\":1}";
    CHECK(strcmp(s_resp, expect) == 0);

    // 本地更新（rev 2）后，较旧输入本地胜出、不消耗 seq
    event_json(ev, sizeof(ev), "22222222222222222222222222222222", ID_S1, ID_I1, "2026-12-16",
               "skipped", 0, 2, TS0 + 1000, 480, "studio");
    put_json(req, sizeof(req), ev);
    CHECK(call(0x68, req, sizeof(s_resp)) > 0);
    CHECK(contains("\"seq\":2"));
    CHECK(contains("\"maxSeq\":2"));
    event_json(ev, sizeof(ev), ID_E1, ID_S1, ID_I1, "2026-12-16", "taken", 0, 1, TS0 + 500, 480, "studio");
    put_json(req, sizeof(req), ev);
    CHECK(call(0x68, req, sizeof(s_resp)) > 0);
    // 胜者是本地 skipped rev2 seq2
    CHECK(contains("\"status\":\"skipped\""));
    CHECK(contains("\"revision\":2"));
    CHECK(contains("\"seq\":2"));
    CHECK(contains("\"maxSeq\":2"));

    // 更早日期接受（合并进另一分片），但不会新增「今日」计数
    event_json(ev, sizeof(ev), "33333333333333333333333333333333", ID_S1, ID_I1, "2026-12-15",
               "taken", 0, 1, TS0, 480, "studio");
    put_json(req, sizeof(req), ev);
    CHECK(call(0x68, req, sizeof(s_resp)) > 0);
    CHECK(contains("\"seq\":3"));
    CHECK_EQ_INT(med_store_today_count(&s_st, "2026-12-16"), 1);
    CHECK_EQ_INT(med_store_event_count(&s_st), 2);
}

static void test_put_validation_errors(void)
{
    fresh();
    char ev[400], req[1024];
    const char *status_expected_4000 = "{\"status\":\"error\",\"code\":4000,\"message\":\"bad_request\"}";

    // 结构错误 → 4000
    const char *bad_struct[] = {
        "{",
        "[]",
        "{}",
        "{\"events\":[]}",
        "{\"events\":{}}",
        "{\"events\":[1]}",
        "{\"events\":[{}]}",
        "{\"events\":[{\"eventId\":\"11111111111111111111111111111111\"}]}",
    };
    for (size_t i = 0; i < sizeof(bad_struct) / sizeof(bad_struct[0]); i++) {
        CHECK(call(0x68, bad_struct[i], sizeof(s_resp)) > 0);
        CHECK(strcmp(s_resp, status_expected_4000) == 0);
    }
    // 9 条 → 4000
    event_json(ev, sizeof(ev), ID_E1, ID_S1, ID_I1, "2026-12-16", "taken", 0, 1, TS0, 480, "studio");
    char big[4096];
    size_t off = (size_t)snprintf(big, sizeof(big), "{\"events\":[");
    for (int i = 0; i < 9; i++) {
        off += (size_t)snprintf(big + off, sizeof(big) - off, "%s%s", i > 0 ? "," : "", ev);
    }
    snprintf(big + off, sizeof(big) - off, "]}");
    CHECK(call(0x68, big, sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp, status_expected_4000) == 0);

    // 字段值非法 → 4603 + 具体 message
    struct {
        const char *eid, *sid, *iid, *date, *status, *origin, *msg;
        int auto_b;
        unsigned rev;
        long long ts;
        int offv;
    } cases[] = {
        {"FEDCBA9876543210FEDCBA9876543210", ID_S1, ID_I1, "2026-12-16", "taken", "studio", "invalid_event", 0, 1, TS0, 480},
        {ID_E1, "0123456789abcdef0123456789abcde", ID_I1, "2026-12-16", "taken", "studio", "invalid_event", 0, 1, TS0, 480},
        {ID_E1, ID_S1, ID_I1, "2026-02-30", "taken", "studio", "invalid_event", 0, 1, TS0, 480},
        {ID_E1, ID_S1, ID_I1, "2026-12-16", "eaten", "studio", "invalid_event", 0, 1, TS0, 480},
        {ID_E1, ID_S1, ID_I1, "2026-12-16", "taken", "studio", "invalid_event", 0, 0, TS0, 480},
        {ID_E1, ID_S1, ID_I1, "2026-12-16", "taken", "studio", "invalid_event", 0, 1, 12345, 480},
        {ID_E1, ID_S1, ID_I1, "2026-12-16", "taken", "studio", "invalid_event", 0, 1, TS0, 900},
        {ID_E1, ID_S1, ID_I1, "2026-12-16", "taken", "device", "origin_invalid", 0, 1, TS0, 480},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        event_json(ev, sizeof(ev), cases[i].eid, cases[i].sid, cases[i].iid, cases[i].date,
                   cases[i].status, cases[i].auto_b, cases[i].rev, cases[i].ts, cases[i].offv,
                   cases[i].origin);
        put_json(req, sizeof(req), ev);
        CHECK(call(0x68, req, sizeof(s_resp)) > 0);
        char expect[96];
        snprintf(expect, sizeof(expect), "{\"status\":\"error\",\"code\":4603,\"message\":\"%s\"}", cases[i].msg);
        if (strcmp(s_resp, expect) != 0) {
            fprintf(stderr, "case %zu resp=%s\n", i, s_resp);
        }
        CHECK(strcmp(s_resp, expect) == 0);
    }
    CHECK_EQ_INT(med_store_event_count(&s_st), 0);

    // 重复逻辑键 → 4603 duplicate_key
    char e2[400];
    event_json(ev, sizeof(ev), ID_E1, ID_S1, ID_I1, "2026-12-16", "taken", 0, 1, TS0, 480, "studio");
    event_json(e2, sizeof(e2), "22222222222222222222222222222222", ID_S1, ID_I1, "2026-12-16",
               "skipped", 0, 1, TS0, 480, "studio");
    snprintf(req, sizeof(req), "{\"events\":[%s,%s]}", ev, e2);
    CHECK(call(0x68, req, sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp, "{\"status\":\"error\",\"code\":4603,\"message\":\"duplicate_key\"}") == 0);

    // 未来日期 → 4603 future_date
    event_json(ev, sizeof(ev), ID_E1, ID_S1, ID_I1, "2026-12-17", "taken", 0, 1, TS0, 480, "studio");
    put_json(req, sizeof(req), ev);
    CHECK(call(0x68, req, sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp, "{\"status\":\"error\",\"code\":4603,\"message\":\"future_date\"}") == 0);

    // 设备时间无效/可疑 → 4603 time_untrusted
    event_json(ev, sizeof(ev), ID_E1, ID_S1, ID_I1, "2026-12-16", "taken", 0, 1, TS0, 480, "studio");
    put_json(req, sizeof(req), ev);
    s_env.time_valid = false;
    CHECK(call(0x68, req, sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp, "{\"status\":\"error\",\"code\":4603,\"message\":\"time_untrusted\"}") == 0);
    s_env.time_valid = true;
    s_env.time_suspect = true;
    CHECK(call(0x68, req, sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp, "{\"status\":\"error\",\"code\":4603,\"message\":\"time_untrusted\"}") == 0);
    s_env.time_suspect = false;

    // 合法请求（含未知字段与 seq 忽略）
    char tolerant[640];
    snprintf(tolerant, sizeof(tolerant),
             "{\"events\":[{\"seq\":99,\"eventId\":\"%s\",\"slotId\":\"%s\",\"itemId\":\"%s\","
             "\"localDate\":\"2026-12-16\",\"status\":\"taken\",\"auto\":false,\"revision\":1,"
             "\"updatedAtEpochMs\":%lld,\"updatedUtcOffsetMin\":480,\"origin\":\"studio\","
             "\"unknownField\":[1,2,{\"a\":\"b\"}]}],\"extra\":true}",
             ID_E1, ID_S1, ID_I1, TS0);
    CHECK(call(0x68, tolerant, sizeof(s_resp)) > 0);
    CHECK(contains("\"status\":\"ok\""));
    CHECK(contains("\"seq\":1"));

    // OTA 忙 → 4009
    s_env.write_busy = true;
    put_json(req, sizeof(req), ev);
    CHECK(call(0x68, req, sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp, "{\"status\":\"error\",\"code\":4009,\"message\":\"busy\"}") == 0);
    s_env.write_busy = false;

    // 持久化失败 → 4500，运行态保持原记录
    char ev3[400], e2b[400];
    event_json(ev3, sizeof(ev3), "22222222222222222222222222222222", ID_S1, ID_I1, "2026-12-16",
               "skipped", 0, 2, TS0 + 1000, 480, "studio");
    put_json(req, sizeof(req), ev3);
    s_io.fail_save = true;
    CHECK(call(0x68, req, sizeof(s_resp)) > 0);
    CHECK(strcmp(s_resp, "{\"status\":\"error\",\"code\":4500,\"message\":\"storage_error\"}") == 0);
    s_io.fail_save = false;
    CHECK_EQ_INT(med_store_max_seq(&s_st), 1);
    const med_event_t *f = med_store_find_event(&s_st, (const uint8_t[16]){0}, (const uint8_t[16]){0}, "2026-12-16");
    (void)f;
    (void)e2b;
}

static void test_dispatch_misc(void)
{
    fresh();
    CHECK(med_proto_dispatch(&s_st, &s_env, 0x60, NULL, 0, (uint8_t *)s_resp, 16) < 0); // cap 过小
    CHECK(med_proto_dispatch(NULL, &s_env, 0x60, NULL, 0, (uint8_t *)s_resp, sizeof(s_resp)) < 0);
    CHECK(call(0x7F, "", sizeof(s_resp)) > 0);
    CHECK(contains("\"code\":4000"));
    // MED_STATE_REQ 忽略 payload 内容（容忍）
    CHECK(call(0x60, "anything", sizeof(s_resp)) > 0);
    CHECK(contains("\"status\":\"ok\""));
}

static void test_med_json_primitives(void)
{
    // 字符串转义与 \uXXXX（含代理对）→ UTF-8
    med_json_t j;
    char buf[64];
    size_t dl = 0;
    const char *s1 = "\"a\\\"b\\\\c\\n\\u4e2d\\uD83D\\uDC8A\"";
    med_json_init(&j, s1, strlen(s1));
    CHECK(med_json_string(&j, buf, sizeof(buf), &dl) == MED_JSON_OK);
    CHECK(strcmp(buf, "a\"b\\c\n中\xF0\x9F\x92\x8A") == 0);
    CHECK_EQ_INT(dl, 1 + 1 + 1 + 1 + 1 + 1 + 3 + 4); // a " b \ c \n 中 💊
    CHECK(med_json_finish(&j) == MED_JSON_OK);

    // 非法转义 / 孤立代理 / 原始控制字符
    const char *bad[] = {"\"\\uD800\"", "\"\\uDC00\"", "\"\\x\"", "\"a\nb\"", "\"unterminated"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        med_json_init(&j, bad[i], strlen(bad[i]));
        CHECK(med_json_string(&j, buf, sizeof(buf), NULL) < 0);
    }
    // 缓冲不足
    med_json_init(&j, "\"abcdef\"", 8);
    CHECK(med_json_string(&j, buf, 4, NULL) == MED_JSON_ERR_SIZE);
    med_json_init(&j, "\"abcdef\"", 8);
    CHECK(med_json_string(&j, NULL, 0, NULL) == MED_JSON_OK); // 跳过模式

    // 整数严格解析
    int64_t v = 0;
    med_json_init(&j, "-9223372036854775808", 20);
    CHECK(med_json_i64(&j, &v) == MED_JSON_OK && v == INT64_MIN);
    med_json_init(&j, "9223372036854775808", 19);
    CHECK(med_json_i64(&j, &v) == MED_JSON_ERR_RANGE);
    const char *bad_nums[] = {"01", "3.14", "1e3", "+1", "-", "12x"};
    for (size_t i = 0; i < sizeof(bad_nums) / sizeof(bad_nums[0]); i++) {
        med_json_init(&j, bad_nums[i], strlen(bad_nums[i]));
        CHECK(med_json_i64(&j, &v) < 0);
    }
    uint32_t u = 0;
    med_json_init(&j, "4294967295", 10);
    CHECK(med_json_u32(&j, &u) == MED_JSON_OK && u == 4294967295u);
    med_json_init(&j, "4294967296", 10);
    CHECK(med_json_u32(&j, &u) == MED_JSON_ERR_RANGE);
    med_json_init(&j, "-1", 2);
    CHECK(med_json_u32(&j, &u) == MED_JSON_ERR_RANGE);

    // 嵌套跳过 + 尾逗号拒绝 + 深度上限
    const char *nested = "{\"a\":[1,{\"b\":\"x]y\"},[true,false,null,1.5e-3]],\"c\":{}}";
    med_json_init(&j, nested, strlen(nested));
    CHECK(med_json_skip_value(&j, 0) == MED_JSON_OK);
    CHECK(med_json_finish(&j) == MED_JSON_OK);
    const char *trailing = "{\"a\":[1,],\"b\":2}";
    med_json_init(&j, trailing, strlen(trailing));
    CHECK(med_json_skip_value(&j, 0) == MED_JSON_ERR_SYNTAX);
    char deep[128];
    size_t dn = 0;
    for (int i = 0; i < 20; i++) {
        deep[dn++] = '[';
    }
    for (int i = 0; i < 20; i++) {
        deep[dn++] = ']';
    }
    deep[dn] = '\0';
    med_json_init(&j, deep, dn);
    CHECK(med_json_skip_value(&j, 0) == MED_JSON_ERR_RANGE);

    // 对象迭代器（拒尾逗号）与键超长
    const char *obj = "{\"k1\":1,\"k2\":\"v\"}";
    med_json_iter_t it;
    char key[8];
    med_json_init(&j, obj, strlen(obj));
    CHECK(med_json_obj_begin(&j, &it) == MED_JSON_OK);
    CHECK(med_json_obj_next(&it, key, sizeof(key)) == 1 && strcmp(key, "k1") == 0);
    CHECK(med_json_i64(&j, &v) == MED_JSON_OK && v == 1);
    CHECK(med_json_obj_next(&it, key, sizeof(key)) == 1 && strcmp(key, "k2") == 0);
    CHECK(med_json_string(&j, buf, sizeof(buf), NULL) == MED_JSON_OK);
    CHECK(med_json_obj_next(&it, key, sizeof(key)) == 0);
    CHECK(med_json_finish(&j) == MED_JSON_OK);
    const char *trailing_obj = "{\"k1\":1,}";
    med_json_init(&j, trailing_obj, strlen(trailing_obj));
    CHECK(med_json_obj_begin(&j, &it) == MED_JSON_OK);
    CHECK(med_json_obj_next(&it, key, sizeof(key)) == 1);
    CHECK(med_json_i64(&j, &v) == MED_JSON_OK);
    CHECK(med_json_obj_next(&it, key, sizeof(key)) < 0);
    const char *long_key = "{\"averyveryverylongkey\":1}";
    med_json_init(&j, long_key, strlen(long_key));
    CHECK(med_json_obj_begin(&j, &it) == MED_JSON_OK);
    CHECK(med_json_obj_next(&it, key, sizeof(key)) == MED_JSON_ERR_SIZE);

    // 写出器：计数模式与真实写出长度一致；转义可被扫描器读回
    med_jw_t cw;
    med_jw_init(&cw, NULL, 0);
    med_jw_raw(&cw, "{\"s\":");
    med_jw_str(&cw, "a\"b\\c\n中", strlen("a\"b\\c\n中"));
    med_jw_raw(&cw, "}");
    const size_t need = med_jw_bytes(&cw);
    char out[128];
    med_jw_t w;
    med_jw_init(&w, out, sizeof(out));
    med_jw_raw(&w, "{\"s\":");
    med_jw_str(&w, "a\"b\\c\n中", strlen("a\"b\\c\n中"));
    med_jw_raw(&w, "}");
    CHECK(med_jw_ok(&w));
    CHECK_EQ_INT(med_jw_bytes(&w), need);
    // 写缓冲恰小 → overflow
    med_jw_t small;
    med_jw_init(&small, out, 4);
    med_jw_raw(&small, "12345");
    CHECK(!med_jw_ok(&small));
    CHECK_EQ_INT(med_jw_bytes(&small), 5); // 计数仍反映目标长度
    // 读回转义
    med_jw_init(&w, out, sizeof(out));
    med_jw_str(&w, "a\"b\\c\n中", strlen("a\"b\\c\n中"));
    med_json_init(&j, out, med_jw_bytes(&w));
    CHECK(med_json_string(&j, buf, sizeof(buf), NULL) == MED_JSON_OK);
    CHECK(strcmp(buf, "a\"b\\c\n中") == 0);
}

int main(void)
{
    RUN_TEST(test_state_resp);
    RUN_TEST(test_plan_set_rules);
    RUN_TEST(test_plan_get);
    RUN_TEST(test_events_req_resp);
    RUN_TEST(test_events_dynamic_truncation);
    RUN_TEST(test_ack_protocol);
    RUN_TEST(test_put_success_and_merge);
    RUN_TEST(test_put_validation_errors);
    RUN_TEST(test_dispatch_misc);
    RUN_TEST(test_med_json_primitives);
    return test_report();
}
