#include "diy_ota.h"
#include "esp_err.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "nvs_flash.h"

static const char *TAG = "app_main";

/* Replace with the server's certificate (or embed it with EMBED_TXTFILES). */
static const char *CLOUD_PEM =
    "-----BEGIN CERTIFICATE-----\n"
    "...\n"
    "-----END CERTIFICATE-----\n";

/* Overrides the library's weak default: runs once after an update. */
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
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    // Wi-Fi / network connection goes here (omitted for brevity).

    const ota_setup_config_t config = {
        .server_url = NULL,               // CONFIG_DIY_OTA_SERVER_URL
        .api_key = "ouk_v1_<device-key>", // from the DIY Manager app (Add Model)
        .model_name = "MyModel",
        .cloud_pem = CLOUD_PEM,
        .secret_pem = NULL,               // RSA private key PEM for encrypted firmware
        .update_done_cb = NULL,           // NULL: restart automatically
    };
    ESP_ERROR_CHECK(diy_ota_setup(&config));
    ESP_ERROR_CHECK(diy_ota_periodic_check(3600, update_prepare));

    // Or, for a one-off check:
    // ESP_ERROR_CHECK(diy_ota_check(update_prepare));
}
