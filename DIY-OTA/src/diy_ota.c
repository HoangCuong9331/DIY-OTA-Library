/**
 * @file diy_ota.c
 * @brief DIY-OTA esp-idf implementation.
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diy_ota.h"
#include "sdkconfig.h"
#include "diy_ota_defaults.h"

#include "cJSON.h"
#include "esp_app_format.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#if CONFIG_ESP_HTTPS_OTA_DECRYPT_CB
#include "esp_encrypted_img.h"
#endif

static const char *TAG = "diy_ota";

#define DIY_OTA_URL_SIZE      512
#define DIY_OTA_RESP_SIZE     1024
#define DIY_OTA_VERSION_SIZE  32

typedef struct {
    char *server_url;
    char *api_key;
    char *model_name;
    char *cloud_pem;
    char *secret_pem; // may be NULL
    diy_ota_update_done_cb_t update_done_cb;
} diy_ota_conf_t;

typedef struct {
    diy_ota_update_prepare_cb_t update_prepare_cb;
    uint32_t interval_sec;
} ota_task_params_t;

static diy_ota_conf_t *s_conf;
static TaskHandle_t s_task;
static volatile bool s_stop_requested;
static SemaphoreHandle_t s_check_lock; // one check at a time

/* ------------------------------------------------------------------ */
/* Diagnostics / rollback                                             */
/* ------------------------------------------------------------------ */

__attribute__((weak)) bool diy_ota_diagnose(void)
{
    /* Default: no diagnostics, always pass. Applications may override. */
    return true;
}

static void confirm_running_image(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(running, &state) != ESP_OK) {
        return;
    }
    if (state != ESP_OTA_IMG_PENDING_VERIFY) {
        return;
    }
    if (diy_ota_diagnose()) {
        ESP_LOGI(TAG, "Diagnostics passed, marking image valid");
        esp_ota_mark_app_valid_cancel_rollback();
    } else {
        ESP_LOGE(TAG, "Diagnostics failed, rolling back");
        esp_ota_mark_app_invalid_rollback_and_reboot();
    }
}

/* ------------------------------------------------------------------ */
/* Helpers                                                            */
/* ------------------------------------------------------------------ */

static char *dup_or_null(const char *s)
{
    return s ? strdup(s) : NULL;
}

static void conf_free(diy_ota_conf_t *c)
{
    if (!c) {
        return;
    }
    free(c->server_url);
    free(c->api_key);
    free(c->model_name);
    free(c->cloud_pem);
    free(c->secret_pem);
    free(c);
}

/** Compares "MAJOR.MINOR.PATCH" strings. Returns 1, 0 or -1. */
static int compare_semver(const char *a, const char *b)
{
    int a1 = 0, a2 = 0, a3 = 0, b1 = 0, b2 = 0, b3 = 0;
    sscanf(a, "%d.%d.%d", &a1, &a2, &a3);
    sscanf(b, "%d.%d.%d", &b1, &b2, &b3);
    if (a1 != b1) return a1 > b1 ? 1 : -1;
    if (a2 != b2) return a2 > b2 ? 1 : -1;
    if (a3 != b3) return a3 > b3 ? 1 : -1;
    return 0;
}

/** GET url with the device key; the body (NUL-terminated) goes into buf. */
static esp_err_t http_get(const char *url, char *buf, size_t buf_size, int *status)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .cert_pem = s_conf->cloud_pem,
        .timeout_ms = CONFIG_DIY_OTA_HTTP_TIMEOUT_MS,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) {
        return ESP_ERR_NO_MEM;
    }

    size_t auth_len = strlen(s_conf->api_key) + sizeof("Bearer ");
    char *auth = malloc(auth_len);
    if (!auth) {
        esp_http_client_cleanup(client);
        return ESP_ERR_NO_MEM;
    }
    snprintf(auth, auth_len, "Bearer %s", s_conf->api_key);
    esp_http_client_set_header(client, "Authorization", auth);
    esp_http_client_set_header(client, "Accept", "application/json");

    esp_err_t err = esp_http_client_open(client, 0);
    if (err == ESP_OK) {
        esp_http_client_fetch_headers(client);
        *status = esp_http_client_get_status_code(client);
        int total = 0;
        int r = 0;
        while (total < (int)buf_size - 1 &&
               (r = esp_http_client_read(client, buf + total, buf_size - 1 - total)) > 0) {
            total += r;
        }
        buf[total] = '\0';
        if (r < 0) {
            err = ESP_FAIL;
        }
    }

    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    free(auth);
    return err;
}

/** Reads a string field from a JSON object into out. */
static esp_err_t json_string(const char *json, const char *key, char *out, size_t out_size)
{
    cJSON *root = cJSON_Parse(json);
    if (!root) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    const cJSON *item = cJSON_GetObjectItem(root, key);
    esp_err_t err = ESP_ERR_INVALID_RESPONSE;
    if (cJSON_IsString(item) && strlen(item->valuestring) < out_size) {
        strcpy(out, item->valuestring);
        err = ESP_OK;
    }
    cJSON_Delete(root);
    return err;
}

/* ------------------------------------------------------------------ */
/* Download + apply                                                   */
/* ------------------------------------------------------------------ */

static esp_err_t check_new_app(const esp_app_desc_t *new_app)
{
    esp_app_desc_t running;
    if (esp_ota_get_partition_description(esp_ota_get_running_partition(), &running) == ESP_OK &&
        compare_semver(new_app->version, running.version) <= 0) {
        ESP_LOGW(TAG, "Downloaded image version %s is not newer than running %s",
                 new_app->version, running.version);
        return ESP_FAIL;
    }
    return ESP_OK;
}

#if CONFIG_ESP_HTTPS_OTA_DECRYPT_CB
/*
 * With CONFIG_ESP_HTTPS_OTA_DECRYPT_CB enabled, esp_https_ota requires a
 * decrypt_cb (begin() fails with ESP_ERR_INVALID_ARG otherwise), frees every
 * data_out buffer after writing it, and esp_https_ota_get_img_desc() returns
 * ESP_ERR_NOT_SUPPORTED. So plain images also go through a callback that
 * copies the data, and the app descriptor is checked in the callback.
 */
typedef struct {
    esp_decrypt_handle_t handle; // NULL for plain images
    bool app_desc_checked;
} decrypt_ctx_t;

/* Checks the new app's version in the first output chunk (image header,
 * segment header and app descriptor). Frees data_out on failure. */
static esp_err_t check_first_chunk(decrypt_ctx_t *ctx, decrypt_cb_arg_t *args)
{
    if (ctx->app_desc_checked) {
        return ESP_OK;
    }
    ctx->app_desc_checked = true;
    const size_t offset = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
    esp_err_t err = ESP_ERR_INVALID_SIZE;
    if (args->data_out_len >= offset + sizeof(esp_app_desc_t)) {
        err = check_new_app((const esp_app_desc_t *)&args->data_out[offset]);
    }
    if (err != ESP_OK) {
        free(args->data_out);
        args->data_out = NULL;
        args->data_out_len = 0;
    }
    return err;
}

static esp_err_t decrypt_cb(decrypt_cb_arg_t *args, void *user_ctx)
{
    if (args == NULL || user_ctx == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    decrypt_ctx_t *ctx = (decrypt_ctx_t *)user_ctx;

    pre_enc_decrypt_arg_t pargs = {
        .data_in = args->data_in,
        .data_in_len = args->data_in_len,
    };
    esp_err_t err = esp_encrypted_img_decrypt_data(ctx->handle, &pargs);
    if (err != ESP_OK && err != ESP_ERR_NOT_FINISHED) {
        return err;
    }

    if (pargs.data_out_len == 0) {
        args->data_out_len = 0;
        return ESP_OK;
    }

    args->data_out = pargs.data_out;
    args->data_out_len = pargs.data_out_len;
    return check_first_chunk(ctx, args);
}

static esp_err_t passthrough_cb(decrypt_cb_arg_t *args, void *user_ctx)
{
    if (args == NULL || user_ctx == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (args->data_in_len == 0) {
        args->data_out_len = 0;
        return ESP_OK;
    }
    char *out = malloc(args->data_in_len); // freed by esp_https_ota after writing
    if (out == NULL) {
        return ESP_ERR_NO_MEM;
    }
    memcpy(out, args->data_in, args->data_in_len);
    args->data_out = out;
    args->data_out_len = args->data_in_len;
    return check_first_chunk((decrypt_ctx_t *)user_ctx, args);
}
#endif

static esp_err_t apply_update(const char *download_url)
{
    esp_http_client_config_t http_cfg = {
        .url = download_url,
        .cert_pem = s_conf->cloud_pem,
        .timeout_ms = CONFIG_DIY_OTA_HTTP_TIMEOUT_MS,
        .keep_alive_enable = true,
    };
    esp_https_ota_config_t ota_cfg = {
        .http_config = &http_cfg,
    };

#if CONFIG_ESP_HTTPS_OTA_DECRYPT_CB
    decrypt_ctx_t dctx = {0};
    if (s_conf->secret_pem) {
        esp_decrypt_cfg_t dcfg = {
            .rsa_priv_key = s_conf->secret_pem,
            .rsa_priv_key_len = strlen(s_conf->secret_pem) + 1, // PEM parser needs the NUL
        };
        dctx.handle = esp_encrypted_img_decrypt_start(&dcfg);
        if (!dctx.handle) {
            ESP_LOGE(TAG, "Cannot start decryption (invalid private key?)");
            return ESP_FAIL;
        }
        ota_cfg.decrypt_cb = decrypt_cb;
        ota_cfg.decrypt_user_ctx = &dctx;
        ota_cfg.enc_img_header_size = esp_encrypted_img_get_header_size();
    } else {
        ota_cfg.decrypt_cb = passthrough_cb; // required while the option is on
        ota_cfg.decrypt_user_ctx = &dctx;
    }
#endif

    esp_https_ota_handle_t ota = NULL;
    esp_err_t err = esp_https_ota_begin(&ota_cfg, &ota);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_https_ota_begin failed: %s", esp_err_to_name(err));
        goto abort_decrypt;
    }

#if !CONFIG_ESP_HTTPS_OTA_DECRYPT_CB
    /* Without the decrypt option the descriptor can be read up front; with it,
     * check_first_chunk() does this inside the callback. */
    {
        esp_app_desc_t desc;
        err = esp_https_ota_get_img_desc(ota, &desc);
        if (err == ESP_OK) {
            err = check_new_app(&desc);
        }
        if (err != ESP_OK) {
            goto abort_ota;
        }
    }
#endif

    while ((err = esp_https_ota_perform(ota)) == ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
        ESP_LOGD(TAG, "Image bytes read: %d", esp_https_ota_get_image_len_read(ota));
    }
    if (err != ESP_OK || !esp_https_ota_is_complete_data_received(ota)) {
        ESP_LOGE(TAG, "Download failed: %s", esp_err_to_name(err));
        if (err == ESP_OK) {
            err = ESP_FAIL;
        }
        goto abort_ota;
    }

#if CONFIG_ESP_HTTPS_OTA_DECRYPT_CB
    if (s_conf->secret_pem) {
        err = esp_encrypted_img_decrypt_end(dctx.handle);
        dctx.handle = NULL;
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Decryption failed: %s", esp_err_to_name(err));
            goto abort_ota;
        }
    }
#endif

    err = esp_https_ota_finish(ota);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_https_ota_finish failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "Update installed");
    return ESP_OK;

abort_ota:
    esp_https_ota_abort(ota);
abort_decrypt:
#if CONFIG_ESP_HTTPS_OTA_DECRYPT_CB
    if (dctx.handle) {
        esp_encrypted_img_decrypt_abort(dctx.handle);
    }
#endif
    return err;
}

/* ------------------------------------------------------------------ */
/* Public API                                                         */
/* ------------------------------------------------------------------ */

esp_err_t diy_ota_setup(const ota_setup_config_t *config)
{
    if (config == NULL || config->api_key == NULL || config->model_name == NULL ||
        config->cloud_pem == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_conf != NULL) {
        return ESP_ERR_INVALID_STATE;
    }
#if !CONFIG_ESP_HTTPS_OTA_DECRYPT_CB
    if (config->secret_pem != NULL) {
        ESP_LOGE(TAG, "secret_pem needs CONFIG_ESP_HTTPS_OTA_DECRYPT_CB=y");
        return ESP_ERR_NOT_SUPPORTED;
    }
#endif

    diy_ota_conf_t *c = calloc(1, sizeof(*c));
    if (!c) {
        return ESP_ERR_NO_MEM;
    }
    c->server_url = strdup(config->server_url ? config->server_url : CONFIG_DIY_OTA_SERVER_URL);
    c->api_key = strdup(config->api_key);
    c->model_name = strdup(config->model_name);
    c->cloud_pem = strdup(config->cloud_pem);
    c->secret_pem = dup_or_null(config->secret_pem);
    c->update_done_cb = config->update_done_cb;
    if (!c->server_url || !c->api_key || !c->model_name || !c->cloud_pem ||
        (config->secret_pem && !c->secret_pem)) {
        conf_free(c);
        return ESP_ERR_NO_MEM;
    }

    s_check_lock = xSemaphoreCreateMutex();
    if (!s_check_lock) {
        conf_free(c);
        return ESP_ERR_NO_MEM;
    }
    s_conf = c;

    confirm_running_image();
    return ESP_OK;
}

esp_err_t diy_ota_check(diy_ota_update_prepare_cb_t update_prepare_cb)
{
    if (s_conf == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTake(s_check_lock, 0) != pdTRUE) {
        ESP_LOGW(TAG, "A check is already running");
        return ESP_OK;
    }

    esp_err_t err = ESP_OK;
    char *url = malloc(DIY_OTA_URL_SIZE);
    char *resp = malloc(DIY_OTA_RESP_SIZE);
    char server_version[DIY_OTA_VERSION_SIZE];
    int status = 0;
    if (!url || !resp) {
        err = ESP_ERR_NO_MEM;
        goto done;
    }

    /* 1. Latest version for this model. */
    snprintf(url, DIY_OTA_URL_SIZE, "%s/api/v2/firmware?model=%s", s_conf->server_url, s_conf->model_name);
    err = http_get(url, resp, DIY_OTA_RESP_SIZE, &status);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Version check failed: %s", esp_err_to_name(err));
        goto done;
    }
    if (status == 404) {
        ESP_LOGI(TAG, "No firmware published for %s yet", s_conf->model_name);
        goto done;
    }
    if (status != 200) {
        ESP_LOGE(TAG, "Version check: HTTP %d %s", status, resp);
        err = ESP_ERR_INVALID_RESPONSE;
        goto done;
    }
    err = json_string(resp, "version", server_version, sizeof(server_version));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Version check: unexpected response");
        goto done;
    }

    esp_app_desc_t running;
    err = esp_ota_get_partition_description(esp_ota_get_running_partition(), &running);
    if (err != ESP_OK) {
        goto done;
    }
    ESP_LOGI(TAG, "Running %s, server has %s", running.version, server_version);
    if (compare_semver(server_version, running.version) <= 0) {
        goto done;
    }

    /* 2. Signed download URL. */
    snprintf(url, DIY_OTA_URL_SIZE, "%s/api/v2/firmware/download/%s/%s",
             s_conf->server_url, s_conf->model_name, server_version);
    err = http_get(url, resp, DIY_OTA_RESP_SIZE, &status);
    if (err != ESP_OK || status != 200) {
        ESP_LOGE(TAG, "Download URL request failed: HTTP %d", status);
        err = err != ESP_OK ? err : ESP_ERR_INVALID_RESPONSE;
        goto done;
    }
    err = json_string(resp, "url", url, DIY_OTA_URL_SIZE);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Download URL: unexpected response");
        goto done;
    }

    /* 3. Let the app prepare, then apply. */
    if (update_prepare_cb) {
        err = update_prepare_cb();
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Update postponed by application: %s", esp_err_to_name(err));
            goto done;
        }
    }

    free(resp);
    resp = NULL;
    err = apply_update(url);
    if (err == ESP_OK) {
        if (s_conf->update_done_cb) {
            s_conf->update_done_cb();
        } else {
            ESP_LOGI(TAG, "Restarting into %s", server_version);
            vTaskDelay(pdMS_TO_TICKS(1000));
            esp_restart();
        }
    }

done:
    free(url);
    free(resp);
    xSemaphoreGive(s_check_lock);
    return err;
}

static void ota_check_task(void *arg)
{
    ota_task_params_t *params = (ota_task_params_t *)arg;
    vTaskDelay(pdMS_TO_TICKS(CONFIG_DIY_OTA_INITIAL_DELAY_SEC * 1000ULL));
    while (!s_stop_requested) {
        diy_ota_check(params->update_prepare_cb);
        if (s_stop_requested) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(params->interval_sec * 1000ULL));
    }
    s_task = NULL;
    vTaskDelete(NULL);
}

esp_err_t diy_ota_periodic_check(uint32_t interval_sec,
                                  diy_ota_update_prepare_cb_t update_prepare_cb)
{
    if (interval_sec == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_conf == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    diy_ota_stop_periodic_check();
    if (s_task != NULL) {
        /* Previous task is finishing an update; it exits on its own. */
        return ESP_ERR_INVALID_STATE;
    }

    static ota_task_params_t params; // lives as long as the task
    params.update_prepare_cb = update_prepare_cb;
    params.interval_sec = interval_sec;
    s_stop_requested = false;

    if (xTaskCreate(ota_check_task, "diy_ota", CONFIG_DIY_OTA_TASK_STACK_SIZE, &params,
                    CONFIG_DIY_OTA_TASK_PRIORITY, &s_task) != pdPASS) {
        s_task = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t diy_ota_stop_periodic_check(void)
{
    if (s_task == NULL) {
        return ESP_OK;
    }
    /* Never kill the task in the middle of a download/flash write. If no
     * check is running the task is sleeping and can be deleted right away;
     * otherwise ask it to exit once the current check is done. */
    if (xSemaphoreTake(s_check_lock, 0) == pdTRUE) {
        vTaskDelete(s_task);
        s_task = NULL;
        xSemaphoreGive(s_check_lock);
    } else {
        s_stop_requested = true;
    }
    return ESP_OK;
}
