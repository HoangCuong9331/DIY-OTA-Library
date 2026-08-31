/**
 * @file diy_ota.c
 * @brief DIY-OTA esp-idf implementation stub.
 *
 */
#include <inttypes.h>
#include "diy_ota.h"
#include "esp_log.h"

static const char *TAG = "diy_ota";

esp_err_t diy_ota_setup(const char *api_key,
                         const char *model_name,
                         const char *cloud_pem,
                         const char *secret_pem,
                         diy_ota_diagnose_cb_t diagnose_cb)
{
    if (api_key == NULL || model_name == NULL || cloud_pem == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    // TODO: store config, init TLS/HTTP client, register diagnose_cb.
    ESP_LOGI(TAG, "diy_ota_setup: model=%s (interface stub)", model_name);
    (void)secret_pem;
    (void)diagnose_cb;

    return ESP_OK;
}

esp_err_t diy_ota_periodic_check(uint32_t interval_sec,
                                  diy_ota_update_prepare_cb_t update_prepare_cb)
{
    if (interval_sec == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    // TODO: create/reconfigure background task that calls diy_ota_check()
    // every interval_sec seconds and invokes update_prepare_cb before apply.
    ESP_LOGI(TAG, "diy_ota_periodic_check: interval=%" PRIu32 "s (interface stub)",
              interval_sec);
    (void)update_prepare_cb;

    return ESP_OK;
}

esp_err_t diy_ota_check(diy_ota_update_prepare_cb_t update_prepare_cb)
{
    // TODO: query server, compare versions, download + apply update,
    // calling update_prepare_cb immediately before applying.
    ESP_LOGI(TAG, "diy_ota_check: (interface stub)");
    (void)update_prepare_cb;

    return ESP_OK;
}
