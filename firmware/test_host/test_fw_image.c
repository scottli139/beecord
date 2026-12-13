#include <stdint.h>
#include <string.h>

#include "fw_image.h"
#include "test.h"

static void put_le32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
    data[2] = (uint8_t)(value >> 16);
    data[3] = (uint8_t)(value >> 24);
}

static void valid_image(uint8_t data[FW_UPDATE_IMAGE_HEADER_LEN])
{
    memset(data, 0, FW_UPDATE_IMAGE_HEADER_LEN);
    data[0] = 0xE9;
    put_le32(data + 32, 0xABCD5432u);
    memcpy(data + 48, "0.6.0-m6", 8);
    memcpy(data + 80, "beecord-amoled-2.06", 19);
}

static void test_layout_and_identity(void)
{
    uint8_t data[FW_UPDATE_IMAGE_HEADER_LEN];
    valid_image(data);
    CHECK_EQ_INT(fw_image_inspect(data, sizeof(data), "beecord-amoled-2.06", "0.6.0-m6"), FW_UPDATE_OK);
    CHECK_EQ_INT(fw_image_inspect(data, 32, "beecord-amoled-2.06", "0.6.0-m6"), FW_UPDATE_ERR_INVALID_IMAGE);
    CHECK_EQ_INT(fw_image_inspect(data, sizeof(data), "beecord-amoled-2.16", "0.6.0-m6"), FW_UPDATE_ERR_WRONG_BOARD);
    CHECK_EQ_INT(fw_image_inspect(data, sizeof(data), "beecord-amoled-2.06", "0.5.4-m5"), FW_UPDATE_ERR_VERSION_REJECTED);
    data[0] = 0;
    CHECK_EQ_INT(fw_image_inspect(data, sizeof(data), "beecord-amoled-2.06", "0.6.0-m6"), FW_UPDATE_ERR_INVALID_IMAGE);
    valid_image(data);
    put_le32(data + 32, 0);
    CHECK_EQ_INT(fw_image_inspect(data, sizeof(data), "beecord-amoled-2.06", "0.6.0-m6"), FW_UPDATE_ERR_INVALID_IMAGE);
    CHECK_EQ_INT(fw_image_inspect(NULL, sizeof(data), "beecord-amoled-2.06", "0.6.0-m6"), FW_UPDATE_ERR_BAD_REQUEST);
    CHECK_EQ_INT(fw_image_inspect(data, sizeof(data), NULL, "0.6.0-m6"), FW_UPDATE_ERR_BAD_REQUEST);
    CHECK_EQ_INT(fw_image_inspect(data, sizeof(data), "beecord-amoled-2.06", NULL), FW_UPDATE_ERR_BAD_REQUEST);
}

int main(void)
{
    RUN_TEST(test_layout_and_identity);
    return test_report();
}
