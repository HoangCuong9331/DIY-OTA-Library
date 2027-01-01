#include "diy_ota.h"
#include "esp_app_desc.h"
#include "esp_err.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "protocol_examples_common.h"

static const char *TAG = "app_main";

/* Optional: runs inside diy_ota_setup() on the first start after an update.
 * Return false to go back to the previous version. */
bool diy_ota_diagnose(void)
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
    ESP_LOGI(TAG, "Hello from version %s", esp_app_get_description()->version);

    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    // Joins the Wi-Fi network set in menuconfig. If it can't, the device
    // restarts, which undoes an update that has not been confirmed yet.
    ESP_ERROR_CHECK(example_connect());

    const ota_setup_config_t config = {
        .server_url = NULL,               // CONFIG_DIY_OTA_SERVER_URL
        .api_key = "ouk_v1_<device-key>", // from the DIY Manager app (Add model)
        .model_name = "MyModel",
        .cloud_pem = NULL,                // NULL: trust the esp-idf CA bundle
        .secret_pem = NULL,               // RSA private key PEM for encrypted firmware
        .update_done_cb = NULL,           // NULL: restart automatically
        .update_failed_cb = NULL,         // optional: undo update_prepare()
    };
    // Call this on every boot, after Wi-Fi. It confirms a new update.
    ESP_ERROR_CHECK(diy_ota_setup(&config));
    ESP_ERROR_CHECK(diy_ota_periodic_check(3600, update_prepare));
}
