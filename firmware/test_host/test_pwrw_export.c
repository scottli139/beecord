#include <stdio.h>
#include <string.h>

#include "../main/sys/pwrw_export.h"
#include "test.h"

static void test_crc32_known_vectors_and_streaming(void)
{
    // 标准 CRC-32/ISO-HDLC 校验向量与边界（与 zlib.crc32 一致）。
    CHECK_EQ_INT(pwrw_crc32("", 0), 0u);
    CHECK_EQ_INT(pwrw_crc32("123456789", 9), 0xCBF43926u);
    CHECK_EQ_INT(pwrw_crc32("a", 1), 0xE8B7BE43u);
    // 分段流式更新与一次性结果一致。
    uint32_t c = pwrw_crc32_begin();
    c = pwrw_crc32_update(c, "1234", 4);
    c = pwrw_crc32_update(c, NULL, 5); // NULL data 不改变 CRC。
    c = pwrw_crc32_update(c, "56789", 5);
    CHECK_EQ_INT(pwrw_crc32_end(c), 0xCBF43926u);

    // 二进制含 0x00 字节也按 len 处理。
    const uint8_t bin[] = {0x00, 0xFF, 0x7F, 0x80, 0x00};
    CHECK_EQ_INT(pwrw_crc32(bin, sizeof(bin)), pwrw_crc32(bin, sizeof(bin)));

    // 落盘 CRC 校验表供 Python zlib.crc32 独立复核（每行 hexbytes,decimal_crc）。
    FILE *f = fopen("build/pwrw_crc_vectors.txt", "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        const char *cases[] = {"", "123456789", "Beecord W2 manifest", "0xDEADBEEF,json\n"};
        for (size_t i = 0; i < 4; ++i) {
            const uint8_t *p = (const uint8_t *)cases[i];
            size_t len = strlen(cases[i]);
            for (size_t k = 0; k < len; ++k) {
                fprintf(f, "%02x", p[k]);
            }
            fprintf(f, ",%u\n", (unsigned)pwrw_crc32(p, len));
        }
        fclose(f);
    }
}

static void test_json_escape_and_redact(void)
{
    char out[256];
    int n = pwrw_json_escape(out, sizeof(out), "a\"b\\c\n\t\x01");
    CHECK_EQ_INT(n, (int)strlen(out));
    CHECK(strcmp(out, "a\\\"b\\\\c\\n\\t\\u0001") == 0);

    // UTF-8 中文原样保留。
    pwrw_json_escape(out, sizeof(out), "早餐后\"药\"");
    CHECK(strcmp(out, "早餐后\\\"药\\\"") == 0);

    // 小缓冲失败返回 -1 且置空。
    CHECK_EQ_INT(pwrw_json_escape(out, 4, "abcdef"), -1);
    CHECK(out[0] == '\0');
    CHECK_EQ_INT(pwrw_json_escape(NULL, 4, "a"), -1);

    char red[32];
    CHECK_EQ_INT(pwrw_export_value_or_redact(true, "维生素", red, sizeof(red)), 10);
    CHECK(strcmp(red, "<redacted>") == 0);
    CHECK_EQ_INT(pwrw_export_value_or_redact(false, "示例标签", red, sizeof(red)), 12);
    CHECK(strcmp(red, "示例标签") == 0);
    CHECK_EQ_INT(pwrw_export_value_or_redact(true, NULL, red, sizeof(red)), 10);
}

static void test_whitelists_and_dirnames(void)
{
    // 固定 6 数据文件名顺序与 PLAN 一致。
    CHECK(strcmp(pwrw_export_fixed_filename(0), "boot_history.jsonl") == 0);
    CHECK(strcmp(pwrw_export_fixed_filename(1), "power_windows.jsonl") == 0);
    CHECK(strcmp(pwrw_export_fixed_filename(2), "runtime_logs.txt") == 0);
    CHECK(strcmp(pwrw_export_fixed_filename(3), "system_snapshot.json") == 0);
    CHECK(strcmp(pwrw_export_fixed_filename(4), "module_counters.json") == 0);
    CHECK(strcmp(pwrw_export_fixed_filename(5), "medical_events.json") == 0);
    CHECK(pwrw_export_fixed_filename(6) == NULL);

    CHECK(pwrw_export_is_known_filename("manifest.json"));
    CHECK(pwrw_export_is_known_filename("core_dump.elf"));
    CHECK(!pwrw_export_is_known_filename("evil.ogg"));
    CHECK(!pwrw_export_is_known_filename("../boot_history.jsonl"));
    CHECK(pwrw_export_is_optional_filename("medical_events.json"));
    CHECK(pwrw_export_is_optional_filename("core_dump.elf"));
    CHECK(!pwrw_export_is_optional_filename("boot_history.jsonl"));

    CHECK(pwrw_export_is_safe_dirname("DIAG_20261225_091500"));
    CHECK(!pwrw_export_is_safe_dirname("DIAG_../escape"));
    CHECK(!pwrw_export_is_safe_dirname("OTHER_20261225"));
    CHECK(!pwrw_export_is_safe_dirname("DIAG_a/b"));

    CHECK(pwrw_export_is_allowed_bundle_file("DIAG_20261225_091500", "manifest.json"));
    CHECK(!pwrw_export_is_allowed_bundle_file("DIAG_20261225_091500", "secret.bin"));
    CHECK(!pwrw_export_is_allowed_bundle_file("DIAG_../x", "manifest.json"));

    char dir[64];
    CHECK_EQ_INT(pwrw_export_make_dirname("20261225_091500", 391, 42, 0, dir, sizeof(dir)), 0);
    CHECK(strcmp(dir, "DIAG_20261225_091500") == 0);
    CHECK_EQ_INT(pwrw_export_make_dirname("20261225_091500", 391, 42, 1, dir, sizeof(dir)), 0);
    CHECK(strcmp(dir, "DIAG_20261225_091500_2") == 0);
    CHECK_EQ_INT(pwrw_export_make_dirname("20261225_091500", 391, 42, 2, dir, sizeof(dir)), 0);
    CHECK(strcmp(dir, "DIAG_20261225_091500_3") == 0);

    // RTC 无效回退 BOOT 命名，非法日期格式也回退。
    CHECK_EQ_INT(pwrw_export_make_dirname(NULL, 391, 42, 0, dir, sizeof(dir)), 0);
    CHECK(strcmp(dir, "DIAG_BOOT391_U42") == 0);
    CHECK_EQ_INT(pwrw_export_make_dirname("bad", 1, 2, 0, dir, sizeof(dir)), 0);
    CHECK(strcmp(dir, "DIAG_BOOT1_U2") == 0);

    // 容量不足返回 -1 且清空。
    CHECK_EQ_INT(pwrw_export_make_dirname(NULL, 391, 42, 0, dir, 10), -1);
    CHECK(dir[0] == '\0');
}

static void make_files(pwrw_manifest_file_t files[7], bool core_present, bool medical_ok)
{
    for (uint32_t i = 0; i < PWRW_EXPORT_FIXED_DATA_COUNT; ++i) {
        memset(&files[i], 0, sizeof(files[i]));
        files[i].name = pwrw_export_fixed_filename(i);
        files[i].ok = true;
        files[i].bytes = 1000u + i;
        files[i].crc32 = 0xCBF43926u + i;
    }
    if (core_present) {
        memset(&files[6], 0, sizeof(files[6]));
        files[6].name = "core_dump.elf";
        files[6].ok = true;
        files[6].bytes = 24576u;
        files[6].crc32 = 0x11223344u;
    }
    if (!medical_ok) {
        files[5].ok = false;
        files[5].error_code = -259;
    }
}

static void init_manifest_ok(pwrw_manifest_in_t *m, pwrw_manifest_file_t *files,
                             pwrw_core_status_t core_status, uint32_t file_count)
{
    memset(m, 0, sizeof(*m));
    m->created_rtc_local = "2026-12-25 09:15:00";
    m->rtc_valid = true;
    m->time_synced = true;
    m->created_epoch_s = 1798187700;
    m->uptime_ms_at_manifest = 123456u;
    m->redact_medication_names = true;
    m->board = "2.16";
    m->device_name = "BCD-XXXX";
    m->fw_version = "0.6.1";
    m->fw_build = 644u;
    m->idf_version = "v5.5.6";
    m->ota_slot = "ota_0";
    m->running_app_elf_sha256 = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    m->ota.state_name = "idle";
    m->ota.last_error_name = "none";
    m->core.status = core_status;
    m->core.size_bytes = core_status == PWRW_CORE_PRESENT ? 24576u : 0u;
    m->core.task = "ui_task";
    m->core.crash_app_elf_sha256 = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    m->log_ring.enabled = true;
    m->log_ring.capacity_bytes = 65536u;
    m->log_ring.exported_bytes = 64000u;
    m->files = files;
    m->file_count = file_count;
}

static void test_manifest_counts_and_auto_status(void)
{
    pwrw_manifest_file_t files[7];
    make_files(files, true, true);
    pwrw_manifest_in_t m;
    init_manifest_ok(&m, files, PWRW_CORE_PRESENT, 7);

    // 含 core 全成功：数据文件 7/7，UI 加 manifest 后 8/8。
    CHECK_EQ_INT(pwrw_manifest_files_expected(&m), 7);
    CHECK_EQ_INT(pwrw_manifest_files_succeeded(&m), 7);
    CHECK(pwrw_manifest_is_ok(&m));

    char json[16384];
    CHECK_EQ_INT(pwrw_manifest_build_json(&m, json, sizeof(json)), 0);
    CHECK(strstr(json, "\"status\":\"ok\"") != NULL);
    CHECK(strstr(json, "\"countScope\":\"data_files_excluding_manifest\",\"filesExpected\":7,\"filesSucceeded\":7") != NULL);
    CHECK(strstr(json, "\"optionalFiles\":[\"core_dump.elf\",\"medical_events.json\"]") != NULL);
    CHECK(strstr(json, "core_dump.elf") != NULL);

    // 无 core dump（ABSENT）：预期 6 个数据文件，全部成功仍 status=ok。
    make_files(files, false, true);
    init_manifest_ok(&m, files, PWRW_CORE_ABSENT, 6);
    CHECK_EQ_INT(pwrw_manifest_files_expected(&m), 6);
    CHECK(pwrw_manifest_is_ok(&m));
    CHECK_EQ_INT(pwrw_manifest_build_json(&m, json, sizeof(json)), 0);
    CHECK(strstr(json, "\"status\":\"ok\"") != NULL);
    CHECK(strstr(json, "\"coreDump\":{\"status\":\"absent\"") != NULL);
    CHECK(strstr(json, "core_dump.elf\",\"status\"") == NULL); // files[] 中不含 core 条目（optionalFiles 仍声明）

    // partial：medical_events.json 失败，其余成功；status 自动 partial。
    make_files(files, true, false);
    init_manifest_ok(&m, files, PWRW_CORE_PRESENT, 7);
    CHECK_EQ_INT(pwrw_manifest_files_expected(&m), 7);
    CHECK_EQ_INT(pwrw_manifest_files_succeeded(&m), 6);
    CHECK(!pwrw_manifest_is_ok(&m));
    CHECK_EQ_INT(pwrw_manifest_build_json(&m, json, sizeof(json)), 0);
    CHECK(strstr(json, "\"status\":\"partial\"") != NULL);
    CHECK(strstr(json, "\"filesExpected\":7,\"filesSucceeded\":6") != NULL);
    CHECK(strstr(json, "\"error\":-259") != NULL);

    // fieldErrors 非空也算 partial，即使文件本身 ok。
    pwrw_manifest_field_err_t ferr = {"module_counters.storage", 259};
    m.field_errors = &ferr;
    m.field_error_count = 1u;
    make_files(files, true, true);
    m.file_count = 7;
    CHECK(!pwrw_manifest_is_ok(&m));

    // core 状态为 ERROR：即便其余文件 ok 也 partial，且 filesExpected 为 7（应有 core）。
    init_manifest_ok(&m, files, PWRW_CORE_ERROR, 7);
    files[6].ok = false;
    files[6].error_code = -5;
    CHECK(!pwrw_manifest_is_ok(&m));
    CHECK_EQ_INT(pwrw_manifest_files_expected(&m), 7);
    CHECK_EQ_INT(pwrw_manifest_build_json(&m, json, sizeof(json)), 0);
    CHECK(strstr(json, "\"status\":\"partial\"") != NULL);

    // file_count 与 core.status 不一致返回 -2。
    m.core.status = PWRW_CORE_ABSENT;
    CHECK_EQ_INT(pwrw_manifest_build_json(&m, json, sizeof(json)), -2);

    // 小缓冲安全失败 -1 不越界。
    init_manifest_ok(&m, files, PWRW_CORE_PRESENT, 7);
    CHECK_EQ_INT(pwrw_manifest_build_json(&m, json, 64), -1);
    CHECK(json[0] == '\0');
}

static void test_manifest_sha_separation_warnings_and_json_file(void)
{
    pwrw_manifest_file_t files[7];
    make_files(files, true, true);
    pwrw_manifest_in_t m;
    init_manifest_ok(&m, files, PWRW_CORE_PRESENT, 7);
    m.core.crash_app_elf_sha256 = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    m.core.panic_reason = "stack overflow";
    m.log_ring.dropped_bytes_total = 1280u;

    char json[16384];
    CHECK_EQ_INT(pwrw_manifest_build_json(&m, json, sizeof(json)), 0);
    // 两个 sha256 分别原样写入，warning 提示不同版本 ELF。
    CHECK(strstr(json, "\"runningAppElfSha256\":\"aaaaaaaa") != NULL);
    CHECK(strstr(json, "\"crashAppElfSha256\":\"bbbbbbbb") != NULL);
    CHECK(strstr(json, "core_dump 为旧版本固件崩溃遗留") != NULL);
    CHECK(strstr(json, "运行日志环存在覆盖丢弃") != NULL);

    // 转义恶意字符串不破坏 JSON 结构。
    m.device_name = "BCD\"引号\\换行\n测试";
    CHECK_EQ_INT(pwrw_manifest_build_json(&m, json, sizeof(json)), 0);
    CHECK(strstr(json, "BCD\\\"引号\\\\换行\\n测试") != NULL);

    // 落盘正常样本供 Python json.loads 校验。
    make_files(files, true, true);
    init_manifest_ok(&m, files, PWRW_CORE_PRESENT, 7);
    CHECK_EQ_INT(pwrw_manifest_build_json(&m, json, sizeof(json)), 0);
    FILE *f = fopen("build/pwrw_export_sample_manifest.json", "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        fwrite(json, 1, strlen(json), f);
        fclose(f);
    }
}

static void test_export_gate_truth_table(void)
{
    pwrw_export_gate_in_t in;
    memset(&in, 0, sizeof(in));
    in.sd_mounted = true;
    in.sd_free_bytes = 64u * 1024u * 1024u;
    CHECK_EQ_INT(pwrw_export_gate_check(&in), PWRW_EXPORT_GATE_OK);

    in.pslog_running = true;
    CHECK_EQ_INT(pwrw_export_gate_check(&in), PWRW_EXPORT_GATE_PSLOG_RUNNING);
    in.sd_free_bytes = PWRW_EXPORT_MIN_FREE_BYTES - 1u;
    CHECK_EQ_INT(pwrw_export_gate_check(&in), PWRW_EXPORT_GATE_LOW_SPACE);
    in.sd_free_bytes = PWRW_EXPORT_MIN_FREE_BYTES;
    CHECK_EQ_INT(pwrw_export_gate_check(&in), PWRW_EXPORT_GATE_PSLOG_RUNNING);
    in.pslog_running = false;
    CHECK_EQ_INT(pwrw_export_gate_check(&in), PWRW_EXPORT_GATE_OK);

    in.dl_busy = true;
    CHECK_EQ_INT(pwrw_export_gate_check(&in), PWRW_EXPORT_GATE_DL_BUSY);
    in.ota_busy = true;
    CHECK_EQ_INT(pwrw_export_gate_check(&in), PWRW_EXPORT_GATE_OTA_BUSY);
    in.rec_busy = true;
    CHECK_EQ_INT(pwrw_export_gate_check(&in), PWRW_EXPORT_GATE_REC_BUSY);
    in.sd_mounted = false;
    CHECK_EQ_INT(pwrw_export_gate_check(&in), PWRW_EXPORT_GATE_NO_SD);
    in.format_busy = true;
    CHECK_EQ_INT(pwrw_export_gate_check(&in), PWRW_EXPORT_GATE_FORMAT_BUSY);
    in.export_running = true;
    CHECK_EQ_INT(pwrw_export_gate_check(&in), PWRW_EXPORT_GATE_EXPORT_RUNNING);
    CHECK_EQ_INT(pwrw_export_gate_check(NULL), PWRW_EXPORT_GATE_NO_SD);
    CHECK(strcmp(pwrw_export_gate_name(PWRW_EXPORT_GATE_OK), "ok") == 0);
    CHECK(strcmp(pwrw_export_gate_name(PWRW_EXPORT_GATE_REC_BUSY), "rec_busy") == 0);
}

int main(void)
{
    RUN_TEST(test_crc32_known_vectors_and_streaming);
    RUN_TEST(test_json_escape_and_redact);
    RUN_TEST(test_whitelists_and_dirnames);
    RUN_TEST(test_manifest_counts_and_auto_status);
    RUN_TEST(test_manifest_sha_separation_warnings_and_json_file);
    RUN_TEST(test_export_gate_truth_table);
    return test_report();
}
