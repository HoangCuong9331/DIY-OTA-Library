/**
 * @file diy_ota.c
 * @brief DIY-OTA esp-idf implementation stub.
 *
 */
#include <inttypes.h>
#include "diy_ota.h"
#include "esp_log.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"

static const char *TAG = "diy_ota";
static ota_setup_config_t *conf;

__attribute__((weak)) bool diy_ota_diagnose(void)
{
    /* Default: no diagnostics, always pass. User can override. */
    return true;
}

esp_err_t diy_ota_setup(const ota_setup_config_t *config)
{
   if (config == NULL ||
        config->api_key == NULL ||
        config->model_name == NULL ||
        config->cloud_pem == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    conf = calloc(1, sizeof(ota_setup_config_t));
    if (conf == NULL) {
        return ESP_ERR_NO_MEM;
    }
    conf->api_key    = strdup(config->api_key);
    conf->model_name = strdup(config->model_name);
    conf->cloud_pem  = strdup(config->cloud_pem);
    conf->secret_pem = config->secret_pem ? strdup(config->secret_pem) : NULL;

    return ESP_OK;
}

esp_err_t diy_ota_periodic_check(uint32_t interval_sec,
                                  diy_ota_update_prepare_cb_t update_prepare_cb)
{
    if (interval_sec == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (conf == NULL) {
        return ESP_FAIL;
    }

    params = calloc(1, sizeof(ota_task_params_t));
    if (params == NULL) {
        return ESP_ERR_NO_MEM;
    }

    params->api_key    = config->api_key;
    params->model_name = config->model_name;
    params->cloud_pem  = config->cloud_pem;
    params->secret_pem = config->secret_pem;
    params->update_prepare_cb = update_prepare_cb;
    params->interval_sec = interval_sec;

    BaseType_t ret = xTaskCreate(ota_check_task, "ota_check_task", 4096, params, 6, &ota_task_handle);
    if (ret != pdPASS) {
        ota_task_params_free(params);
        return ESP_FAIL;
    }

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

static void ota_task_params_free(ota_task_params_t *params)
{
    if (params == NULL) {
        return;
    }

    free(params->api_key);
    free(params->model_name);
    free(params->cloud_pem);
    free(params->secret_pem); // safe even if NULL
    free(params);
}

static void ota_check_task(void *pvParameters) {
    while (1) {
        ota_task_params_t *params = (ota_task_params_t *)pvParameters;

        vTaskDelay(params->interval_sec * 1000 / portTICK_PERIOD_MS);
        // params->update_prepare_cb(void);

        const char *url = "https://piruka.ddns.net:8443/api/v1/firmware?model=" params->model_name;
        http_request_t *req = calloc(1, sizeof(http_request_t));
        if (!req) {
            ESP_LOGE(TAG, "Failed to allocate http_request_t");
            continue;
        }
        req->cert_pem = (const char *)params->cloud_pem;
        req->on_success = firmware_check_success;
        req->on_failure = firmware_check_failure;
        req->url = url;

        http_client_request_async(req, "http_get_firmware_task", 8192, 6);
    }
}
