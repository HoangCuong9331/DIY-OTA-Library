// Puts FW_VERSION into the firmware file. You don't need to edit this file,
// but keep it in your sketch: without it, the device rejects every update.
//
// The Arduino IDE can't set ESP-IDF's PROJECT_VER, so this replaces ESP-IDF's
// weak esp_app_desc with one that holds FW_VERSION.
#include "sdkconfig.h"
#include "esp_app_desc.h"
#include "version.h"

const __attribute__((used)) __attribute__((section(".rodata_desc"))) esp_app_desc_t esp_app_desc = {
    .magic_word = ESP_APP_DESC_MAGIC_WORD,
    .version = FW_VERSION,
    .project_name = "arduino-sketch",
    .time = __TIME__,
    .date = __DATE__,
    .idf_ver = "arduino",
    // The bootloader refuses to start the app if these are missing.
    .min_efuse_blk_rev_full = CONFIG_ESP_EFUSE_BLOCK_REV_MIN_FULL,
    .max_efuse_blk_rev_full = CONFIG_ESP_EFUSE_BLOCK_REV_MAX_FULL,
    .mmu_page_size = 31 - __builtin_clz(CONFIG_MMU_PAGE_SIZE),
};

_Static_assert(sizeof(FW_VERSION) <= sizeof(esp_app_desc.version), "FW_VERSION is too long");
