#include "diy_ota.h"
#include "esp_err.h"
#include "esp_log.h"

static const char *TAG = "app_main";

static const char *CLOUD_PEM =
    "-----BEGIN CERTIFICATE-----\n"
    "...\n"
    "-----END CERTIFICATE-----\n";

static bool diagnose(void)
{
    // e.g. check that a critical sensor is responding, battery is ok, etc.
    return true;
}

static esp_err_t update_prepare(void)
{
    ESP_LOGI(TAG, "About to apply an update, preparing...");
    // e.g. flush logs, persist state, gracefully close connections.
    return ESP_OK;
}

void app_main(void)
{
    // Wi-Fi / network init goes here (omitted for brevity).

    ESP_ERROR_CHECK(diy_ota_setup("my-api-key",
                                   "my-model-name",
                                   CLOUD_PEM,
                                   NULL /* secret_pem */,
                                   diagnose));

    ESP_ERROR_CHECK(diy_ota_periodic_check(3600, update_prepare));

    // Or, for a one-off check:
    // ESP_ERROR_CHECK(diy_ota_check(update_prepare));
}
