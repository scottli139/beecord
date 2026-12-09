// buzz_sdcard_format 真实调用链宿主回归测试（2026-12-09 手动格式化阻断修复）。
// 直接编译真实 ../main/storage/buzz_sdcard.c；板级挂载/卸载/取卡与 IDF
// esp_vfs_fat_sdcard_format 由本文件 mock 注入，opendir 成败用真实临时目录控制。
// 防回归点：旧实现对所有已挂载卡直接返回 ESP_ERR_INVALID_STATE（2.16 设置页
// 手动格式化必然失败）；本测试断言已挂载卡必须走 esp_vfs_fat_sdcard_format。
#include <sys/stat.h>
#include <unistd.h>

#include "test.h"

#include "board.h"
#include "buzz_sdcard.h"

// ---------- mock 板级 / VFS ----------

static int s_mount_calls;
static bool s_mount_fmt_flag;
static esp_err_t s_mount_ret;
static int s_unmount_calls;
static int s_vfs_format_calls;
static esp_err_t s_vfs_format_ret;
static sdmmc_card_t s_card;

esp_err_t board_sdcard_mount(bool format_if_mount_failed)
{
    s_mount_calls++;
    s_mount_fmt_flag = format_if_mount_failed;
    return s_mount_ret;
}

esp_err_t board_sdcard_unmount(void)
{
    s_unmount_calls++;
    return ESP_OK;
}

sdmmc_card_t *board_sdcard_get(void)
{
    return &s_card;
}

esp_err_t esp_vfs_fat_sdcard_format(const char *base_path, sdmmc_card_t *card)
{
    (void)base_path;
    (void)card;
    s_vfs_format_calls++;
    return s_vfs_format_ret;
}

// ---------- buzz_sdcard.c 其它依赖（cleanup_orphans 用，本测试不触发） ----------

esp_err_t rec_meta_remove(const char *audio_name)
{
    (void)audio_name;
    return ESP_OK;
}

bool buzz_file_orphan_candidate(const char *name, uint32_t size, bool is_regular)
{
    (void)name;
    (void)size;
    (void)is_regular;
    return false;
}

// ---------- 用例工具 ----------

static void reset_mocks(void)
{
    s_mount_calls = 0;
    s_mount_fmt_flag = false;
    s_mount_ret = ESP_OK;
    s_unmount_calls = 0;
    s_vfs_format_calls = 0;
    s_vfs_format_ret = ESP_OK;
}

static void mount_dir_create(void)
{
    (void)mkdir(BOARD_SD_MOUNT_POINT, 0755);
}

static void mount_dir_remove(void)
{
    (void)rmdir(BOARD_SD_MOUNT_POINT);
}

// 使 buzz_sdcard 进入已挂载态（probe 成功）；目录须已存在
static void enter_mounted(void)
{
    mount_dir_create();
    CHECK_EQ_INT(buzz_sdcard_probe(), ESP_OK);
    CHECK(buzz_sdcard_mounted());
}

// 使 buzz_sdcard 进入未挂载态（probe 挂载失败）
static void enter_unmounted(void)
{
    s_mount_ret = ESP_FAIL;
    CHECK(buzz_sdcard_probe() != ESP_OK);
    CHECK(!buzz_sdcard_mounted());
    s_mount_ret = ESP_OK;
}

// ---------- 用例 ----------

// 核心防回归：已挂载健康卡手动格式化必须走 esp_vfs_fat_sdcard_format 并成功，
// 不得再返回 ESP_ERR_INVALID_STATE，也不得走 mount_card 重挂路径。
static void test_mounted_manual_format_succeeds(void)
{
    reset_mocks();
    enter_mounted();
    CHECK_EQ_INT(buzz_sdcard_format(), ESP_OK);
    CHECK_EQ_INT(s_vfs_format_calls, 1);
    CHECK_EQ_INT(s_mount_calls, 1); // 仅 probe 那次；格式化未走 mount_card
    CHECK(buzz_sdcard_mounted());
    CHECK_EQ_INT(buzz_sdcard_last_error(), ESP_OK);
}

// 已挂载卡 mkfs 失败（旧 FS 仍挂载）：错误如实上传，保持挂载可显式重试。
static void test_mounted_format_mkfs_fails_keeps_mounted(void)
{
    reset_mocks();
    enter_mounted();
    s_vfs_format_ret = ESP_FAIL;
    CHECK_EQ_INT(buzz_sdcard_format(), ESP_FAIL);
    CHECK_EQ_INT(s_vfs_format_calls, 1);
    CHECK(buzz_sdcard_mounted()); // 旧 FS 仍在，允许显式重试
    CHECK_EQ_INT(buzz_sdcard_last_error(), ESP_FAIL);
}

// IDF 怪癖：mkfs 成功但重挂失败时 esp_vfs_fat_sdcard_format 也返回 ESP_OK
// （资源已回收）。必须以根目录可打开性复核——不可打开即如实报失败且未挂载。
static void test_mounted_format_ok_but_remount_lost(void)
{
    reset_mocks();
    enter_mounted();
    mount_dir_remove(); // 模拟重挂后根目录不可打开
    s_vfs_format_ret = ESP_OK;
    CHECK_EQ_INT(buzz_sdcard_format(), ESP_FAIL);
    CHECK_EQ_INT(s_vfs_format_calls, 1);
    CHECK(!buzz_sdcard_mounted());
    CHECK_EQ_INT(buzz_sdcard_last_error(), ESP_FAIL);
}

// 2.06 未识别卡流程不变：未挂载时走 mount_card(format_if_mount_failed=true)。
static void test_unmounted_format_uses_mount_card(void)
{
    reset_mocks();
    enter_unmounted();
    mount_dir_create();
    CHECK_EQ_INT(buzz_sdcard_format(), ESP_OK);
    CHECK_EQ_INT(s_mount_calls, 2); // probe 失败那次 + 格式化重挂
    CHECK(s_mount_fmt_flag);        // format_if_mount_failed=true
    CHECK_EQ_INT(s_vfs_format_calls, 0); // 未挂载卡不调用已挂载格式化
    CHECK(buzz_sdcard_mounted());
    CHECK_EQ_INT(buzz_sdcard_last_error(), ESP_OK);
}

// 未识别卡重挂失败：错误上传、保持未挂载、不调用已挂载格式化。
static void test_unmounted_format_mount_fails(void)
{
    reset_mocks();
    enter_unmounted();
    mount_dir_create();
    s_mount_ret = ESP_FAIL;
    CHECK_EQ_INT(buzz_sdcard_format(), ESP_FAIL);
    CHECK_EQ_INT(s_vfs_format_calls, 0);
    CHECK(!buzz_sdcard_mounted());
    CHECK_EQ_INT(buzz_sdcard_last_error(), ESP_FAIL);
}

int main(void)
{
    RUN_TEST(test_mounted_manual_format_succeeds);
    RUN_TEST(test_mounted_format_mkfs_fails_keeps_mounted);
    RUN_TEST(test_mounted_format_ok_but_remount_lost);
    RUN_TEST(test_unmounted_format_uses_mount_card);
    RUN_TEST(test_unmounted_format_mount_fails);
    mount_dir_remove();
    return test_report();
}
