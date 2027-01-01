/**
 * @file diy_ota_defaults.h
 * @brief Default settings for builds that don't run Kconfig (Arduino IDE).
 *
 * ESP-IDF builds take these values from menuconfig, so nothing here applies
 * to them. Keep the defaults the same as in Kconfig.
 */
#pragma once

#include "sdkconfig.h"

#ifndef CONFIG_DIY_OTA_SERVER_URL
#define CONFIG_DIY_OTA_SERVER_URL "https://piruka.ddns.net:9443"
#endif

#ifndef CONFIG_DIY_OTA_INITIAL_DELAY_SEC
#define CONFIG_DIY_OTA_INITIAL_DELAY_SEC 60
#endif

#ifndef CONFIG_DIY_OTA_HTTP_TIMEOUT_MS
#define CONFIG_DIY_OTA_HTTP_TIMEOUT_MS 10000
#endif

#ifndef CONFIG_DIY_OTA_ROLLBACK_RETRY_SEC
#define CONFIG_DIY_OTA_ROLLBACK_RETRY_SEC 86400
#endif

#ifndef CONFIG_DIY_OTA_TASK_STACK_SIZE
#define CONFIG_DIY_OTA_TASK_STACK_SIZE 8192
#endif

#ifndef CONFIG_DIY_OTA_TASK_PRIORITY
#define CONFIG_DIY_OTA_TASK_PRIORITY 5
#endif
