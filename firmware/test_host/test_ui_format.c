// ui_format 宿主单测：时长/容量格式化 + 录音文件 ID 起录时间解析。
#include <string.h>

#include "test.h"
#include "ui_format.h"

static void test_duration_formats(void)
{
    char buf[16];
    ui_format_duration(0, buf, sizeof(buf));
    CHECK(strcmp(buf, "00:00") == 0);
    ui_format_duration(767000u, buf, sizeof(buf));
    CHECK(strcmp(buf, "12:47") == 0);
    ui_format_duration(3599999u, buf, sizeof(buf));
    CHECK(strcmp(buf, "59:59") == 0);
    ui_format_duration(3600000u, buf, sizeof(buf));
    CHECK(strcmp(buf, "01:00:00") == 0);
    ui_format_duration(3723000u, buf, sizeof(buf));
    CHECK(strcmp(buf, "01:02:03") == 0);
}

static void test_size_formats(void)
{
    char buf[20];
    ui_format_size(0, buf, sizeof(buf));
    CHECK(strcmp(buf, "0 B") == 0);
    ui_format_size(512, buf, sizeof(buf));
    CHECK(strcmp(buf, "512 B") == 0);
    ui_format_size(2048, buf, sizeof(buf));
    CHECK(strcmp(buf, "2 KB") == 0);
    ui_format_size(4404019u, buf, sizeof(buf)); // 4.2 MB（原型列表首条）
    CHECK(strcmp(buf, "4.2 MB") == 0);
}

static void test_file_date_parses_firmware_names(void)
{
    char buf[16];
    CHECK(ui_format_file_date("REC_20261208_141800_A1B2.OGG", buf, sizeof(buf)));
    CHECK(strcmp(buf, "12-08 14:18") == 0);
    CHECK(ui_format_file_date("REC_20260101_000000_0000.WAV", buf, sizeof(buf)));
    CHECK(strcmp(buf, "01-01 00:00") == 0);
    CHECK(ui_format_file_date("REC_20991231_235959_FFFF.OGG", buf, sizeof(buf)));
    CHECK(strcmp(buf, "12-31 23:59") == 0);
}

static void test_file_date_rejects_untrusted_names(void)
{
    char buf[16];
    // RTC 无效期的 UUID 派生名 / 旧序号名 / 非录音文件：一律不显示日期（不编造）
    CHECK(!ui_format_file_date("REC_3FA2B1C4D5E6.OGG", buf, sizeof(buf)));
    CHECK(!ui_format_file_date("REC_0024.OGG", buf, sizeof(buf)));
    CHECK(!ui_format_file_date("SNAP.BMP", buf, sizeof(buf)));
    CHECK(!ui_format_file_date("REC_20261308_141800_A1B2.OGG", buf, sizeof(buf))); // 月 13
    CHECK(!ui_format_file_date("REC_20261232_141800_A1B2.OGG", buf, sizeof(buf))); // 日 32
    CHECK(!ui_format_file_date("REC_20261208_241800_A1B2.OGG", buf, sizeof(buf))); // 时 24
    CHECK(!ui_format_file_date("REC_20261208_146000_A1B2.OGG", buf, sizeof(buf))); // 分 60
    CHECK(!ui_format_file_date("REC_2026120_141800_A1B2.OGG", buf, sizeof(buf)));  // 日期段短
    CHECK(!ui_format_file_date("rec_20261208_141800_a1b2.ogg", buf, sizeof(buf))); // 小写前缀
    CHECK(!ui_format_file_date(NULL, buf, sizeof(buf)));
    CHECK(!ui_format_file_date("", buf, sizeof(buf)));
}

int main(void)
{
    RUN_TEST(test_duration_formats);
    RUN_TEST(test_size_formats);
    RUN_TEST(test_file_date_parses_firmware_names);
    RUN_TEST(test_file_date_rejects_untrusted_names);
    return test_report();
}
