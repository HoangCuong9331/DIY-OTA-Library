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
#include "esp_app_desc.h"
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
#include "esp_random.h"
#include "mbedtls/pk.h"
#if !CONFIG_PRE_ENCRYPTED_OTA_USE_RSA || CONFIG_PRE_ENCRYPTED_RSA_USE_DS
#error "DIY-OTA needs CONFIG_PRE_ENCRYPTED_OTA_USE_RSA=y, with CONFIG_PRE_ENCRYPTED_RSA_USE_DS off"
#endif
#endif
#if CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
#include "esp_crt_bundle.h"
#endif

static const char *TAG = "diy_ota";

#define DIY_OTA_URL_SIZE      1024
#define DIY_OTA_RESP_SIZE     4096
#define DIY_OTA_VERSION_SIZE  32

typedef struct {
    char *server_url;
    char *api_key;
    char *model_name;
    char *cloud_pem;  // may be NULL: use the CA bundle
    char *secret_pem; // may be NULL
    diy_ota_update_done_cb_t update_done_cb;
    diy_ota_update_failed_cb_t update_failed_cb;
    uint32_t rollback_retry_sec;
} diy_ota_conf_t;

typedef struct {
    diy_ota_update_prepare_cb_t update_prepare_cb;
    uint32_t interval_sec;
} ota_task_params_t;

static diy_ota_conf_t *s_conf;
static TaskHandle_t s_task;
static ota_task_params_t s_params;
static volatile bool s_stop_requested;
static portMUX_TYPE s_task_mux = portMUX_INITIALIZER_UNLOCKED; // s_task, s_params, s_stop_requested
static SemaphoreHandle_t s_check_lock; // one check at a time
static SemaphoreHandle_t s_ctrl_lock;  // one start or stop at a time; never held while waiting for s_check_lock
static bool s_restart_pending;         // installed, waiting for the app to restart; under s_check_lock
static char s_rolled_back[DIY_OTA_VERSION_SIZE]; // version that was undone, or ""; set once by setup
static TickType_t s_rolled_back_since;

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
        esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Cannot confirm the update: %s", esp_err_to_name(err));
        }
    } else {
        ESP_LOGE(TAG, "Diagnostics failed, rolling back");
        esp_err_t err = esp_ota_mark_app_invalid_rollback_and_reboot(); // returns only on failure
        ESP_LOGE(TAG, "Cannot roll back: %s", esp_err_to_name(err));
    }
}

/** Finds the version that the bootloader or diy_ota_diagnose() undid, if any.
 *  ESP-IDF keeps this until the slot is used again, so it survives restarts. */
static void remember_rolled_back_version(void)
{
    const esp_partition_t *undone = esp_ota_get_last_invalid_partition();
    esp_app_desc_t desc;
    if (undone == NULL || undone == esp_ota_get_running_partition() ||
        esp_ota_get_partition_description(undone, &desc) != ESP_OK) {
        return;
    }
    snprintf(s_rolled_back, sizeof(s_rolled_back), "%.*s", (int)sizeof(desc.version) - 1, desc.version);
    s_rolled_back_since = xTaskGetTickCount();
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

/** Seconds to ticks. pdMS_TO_TICKS() overflows after 71 minutes at 1000 Hz. */
static TickType_t sec_to_ticks(uint32_t sec)
{
    uint64_t ticks = (uint64_t)sec * configTICK_RATE_HZ;
    return ticks < portMAX_DELAY ? (TickType_t)ticks : portMAX_DELAY - 1;
}

/** Verify the server with cloud_pem, or with the CA bundle when it is not set. */
static void set_server_verification(esp_http_client_config_t *cfg)
{
    if (s_conf->cloud_pem) {
        cfg->cert_pem = s_conf->cloud_pem;
        return;
    }
#if CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
    cfg->crt_bundle_attach = esp_crt_bundle_attach;
#endif
}

/** GET url with the device key; the body (NUL-terminated) goes into buf. */
static esp_err_t http_get(const char *url, char *buf, size_t buf_size, int *status)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = CONFIG_DIY_OTA_HTTP_TIMEOUT_MS,
        .buffer_size_tx = DIY_OTA_URL_SIZE, // the request line holds the URL
    };
    set_server_verification(&cfg);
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
    if (err == ESP_OK && esp_http_client_fetch_headers(client) < 0) {
        err = ESP_FAIL;
    }
    if (err == ESP_OK) {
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
        } else if (total == (int)buf_size - 1) {
            ESP_LOGE(TAG, "Server response is too long");
            err = ESP_ERR_INVALID_SIZE;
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
    const char *running = esp_app_get_description()->version;
    if (compare_semver(new_app->version, running) <= 0) {
        // Error level: the Arduino core leaves warnings out of the build.
        ESP_LOGE(TAG, "Downloaded image version %s is not newer than running %s",
                 new_app->version, running);
        return ESP_ERR_INVALID_VERSION;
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
    if (args->data_out_len > 0 && (uint8_t)args->data_out[0] != ESP_IMAGE_HEADER_MAGIC) {
        ESP_LOGE(TAG, "The file is not an app image%s",
                 ctx->handle ? "" : ". If it is encrypted, set secret_pem");
        err = ESP_ERR_OTA_VALIDATE_FAILED;
    } else if (args->data_out_len >= offset + sizeof(esp_app_desc_t)) {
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
        free(pargs.data_out); // may be allocated already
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

static int key_check_random(void *ctx, unsigned char *out, size_t len)
{
    (void)ctx;
    esp_fill_random(out, len);
    return 0;
}

/** Finds a wrong or damaged key at setup instead of at the first update. */
static bool is_rsa3072_private_key(const char *pem)
{
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    int ret = mbedtls_pk_parse_key(&pk, (const unsigned char *)pem, strlen(pem) + 1, NULL, 0,
                                   key_check_random, NULL);
    bool ok = ret == 0 && mbedtls_pk_get_type(&pk) == MBEDTLS_PK_RSA &&
              mbedtls_pk_get_bitlen(&pk) == 3072;
    mbedtls_pk_free(&pk);
    if (!ok) {
        ESP_LOGE(TAG, "secret_pem is not a valid RSA-3072 private key (-0x%04x)", (unsigned)-ret);
    }
    return ok;
}
#endif

static esp_err_t apply_update(const char *download_url)
{
    esp_http_client_config_t http_cfg = {
        .url = download_url,
        .timeout_ms = CONFIG_DIY_OTA_HTTP_TIMEOUT_MS,
        .keep_alive_enable = true,
        .buffer_size_tx = DIY_OTA_URL_SIZE,
    };
    set_server_verification(&http_cfg);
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
            ESP_LOGE(TAG, "Cannot start decryption: out of memory");
            return ESP_ERR_NO_MEM;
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
        } else {
            ESP_LOGE(TAG, "Cannot read the new app: %s. If the file is encrypted, set secret_pem",
                     esp_err_to_name(err));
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
        if (err == ESP_OK) {
            err = ESP_ERR_INVALID_SIZE; // the connection closed early
        }
        ESP_LOGE(TAG, "Download failed: %s", esp_err_to_name(err));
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
    if (config == NULL || config->api_key == NULL || config->model_name == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_conf != NULL) {
        return ESP_ERR_INVALID_STATE;
    }
#if !CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
    if (config->cloud_pem == NULL) {
        ESP_LOGE(TAG, "Without cloud_pem, CONFIG_MBEDTLS_CERTIFICATE_BUNDLE=y is needed");
        return ESP_ERR_NOT_SUPPORTED;
    }
#endif
#if !CONFIG_ESP_HTTPS_OTA_DECRYPT_CB
    if (config->secret_pem != NULL) {
        ESP_LOGE(TAG, "secret_pem needs CONFIG_ESP_HTTPS_OTA_DECRYPT_CB=y");
        return ESP_ERR_NOT_SUPPORTED;
    }
#else
    // Before confirm_running_image(), so an update with a bad key is undone.
    if (config->secret_pem != NULL && !is_rsa3072_private_key(config->secret_pem)) {
        return ESP_ERR_INVALID_ARG;
    }
#endif

    diy_ota_conf_t *c = calloc(1, sizeof(*c));
    if (!c) {
        return ESP_ERR_NO_MEM;
    }
    c->server_url = strdup(config->server_url ? config->server_url : CONFIG_DIY_OTA_SERVER_URL);
    c->api_key = strdup(config->api_key);
    c->model_name = strdup(config->model_name);
    c->cloud_pem = dup_or_null(config->cloud_pem);
    c->secret_pem = dup_or_null(config->secret_pem);
    c->update_done_cb = config->update_done_cb;
    c->update_failed_cb = config->update_failed_cb;
    c->rollback_retry_sec = config->rollback_retry_sec ? config->rollback_retry_sec
                                                       : CONFIG_DIY_OTA_ROLLBACK_RETRY_SEC;
    if (!c->server_url || !c->api_key || !c->model_name ||
        (config->cloud_pem && !c->cloud_pem) ||
        (config->secret_pem && !c->secret_pem)) {
        conf_free(c);
        return ESP_ERR_NO_MEM;
    }

    if (!s_check_lock) { // kept if an earlier setup ran out of memory
        s_check_lock = xSemaphoreCreateMutex();
    }
    if (!s_ctrl_lock) {
        s_ctrl_lock = xSemaphoreCreateMutex();
    }
    if (!s_check_lock || !s_ctrl_lock) {
        conf_free(c);
        return ESP_ERR_NO_MEM;
    }
    s_conf = c;

    confirm_running_image();
    remember_rolled_back_version();
    return ESP_OK;
}

/** True while it is too early to try the version that was rolled back again. */
static bool must_wait_after_rollback(const char *server_version)
{
    if (s_rolled_back[0] == '\0' || compare_semver(server_version, s_rolled_back) != 0) {
        return false;
    }
    TickType_t waited = xTaskGetTickCount() - s_rolled_back_since;
    TickType_t wait = sec_to_ticks(s_conf->rollback_retry_sec);
    if (waited >= wait) {
        s_rolled_back[0] = '\0';
        return false;
    }
    // Error level: the Arduino core leaves warnings out of the build.
    ESP_LOGE(TAG, "Version %s was rolled back. Trying it again in %" PRIu32 " seconds",
             server_version, (uint32_t)((wait - waited) / configTICK_RATE_HZ));
    return true;
}

/** An app built for another flash mode than the bootloader can start, but reads
 *  wrong data from flash, so it can't install updates. */
static bool flash_reads_work(void)
{
    const char *version = esp_app_get_description()->version;
    esp_app_desc_t in_flash;
    esp_err_t err = esp_ota_get_partition_description(esp_ota_get_running_partition(), &in_flash);
    if (err == ESP_OK && strncmp(in_flash.version, version, sizeof(in_flash.version)) == 0) {
        return true;
    }
    ESP_LOGE(TAG, "Cannot update: flash returns wrong data. The app and bootloader probably use "
             "different flash modes (QIO/DIO). Flash both from one build over USB");
    return false;
}

esp_err_t diy_ota_check(diy_ota_update_prepare_cb_t update_prepare_cb)
{
    if (s_conf == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTake(s_check_lock, 0) != pdTRUE) {
        /* No log here: stop_locked() may be deleting this task right now, and
         * the log lock would stay taken. */
        return ESP_ERR_NOT_FINISHED;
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
    if (s_restart_pending) {
        ESP_LOGI(TAG, "Update installed, waiting for a restart");
        goto done;
    }

    if (!flash_reads_work()) {
        err = ESP_ERR_NOT_SUPPORTED;
        goto done;
    }

    /* 1. Latest version for this model. */
    snprintf(url, DIY_OTA_URL_SIZE, "%s/api/v2/firmware?model=%s", s_conf->server_url, s_conf->model_name);
    err = http_get(url, resp, DIY_OTA_RESP_SIZE, &status);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Version check failed: %s", esp_err_to_name(err));
        goto done;
    }
    if (status == 404 && strstr(resp, "model not found")) {
        ESP_LOGE(TAG, "The server has no model named %s", s_conf->model_name);
        err = ESP_ERR_NOT_FOUND;
        goto done;
    }
    if (status == 404 && strstr(resp, "no firmware for model")) {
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

    const char *running = esp_app_get_description()->version;
    ESP_LOGI(TAG, "Running %s, server has %s", running, server_version);
    if (compare_semver(server_version, running) <= 0 || must_wait_after_rollback(server_version)) {
        goto done;
    }

    /* 2. Signed download URL. */
    snprintf(url, DIY_OTA_URL_SIZE, "%s/api/v2/firmware/download/%s/%s",
             s_conf->server_url, s_conf->model_name, server_version);
    err = http_get(url, resp, DIY_OTA_RESP_SIZE, &status);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Download URL request failed: %s", esp_err_to_name(err));
        goto done;
    }
    if (status != 200) {
        ESP_LOGE(TAG, "Download URL request failed: HTTP %d %s", status, resp);
        err = ESP_ERR_INVALID_RESPONSE;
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
        s_restart_pending = true;
        if (s_conf->update_done_cb) {
            s_conf->update_done_cb();
        } else {
            ESP_LOGI(TAG, "Restarting into %s", server_version);
            vTaskDelay(pdMS_TO_TICKS(1000));
            esp_restart();
        }
    } else if (s_conf->update_failed_cb) {
        s_conf->update_failed_cb(err);
    }

done:
    free(url);
    free(resp);
    xSemaphoreGive(s_check_lock);
    return err;
}

/** Reads the current settings. Returns false, and lets go of s_task, when the
 *  task was asked to stop. */
static bool task_should_run(ota_task_params_t *params)
{
    taskENTER_CRITICAL(&s_task_mux);
    bool run = !s_stop_requested;
    if (run) {
        *params = s_params;
    } else {
        s_task = NULL;
    }
    taskEXIT_CRITICAL(&s_task_mux);
    return run;
}

static void ota_check_task(void *arg)
{
    (void)arg;
    ota_task_params_t params;
    vTaskDelay(sec_to_ticks(CONFIG_DIY_OTA_INITIAL_DELAY_SEC));
    while (task_should_run(&params)) {
        diy_ota_check(params.update_prepare_cb);
        if (!task_should_run(&params)) { // the settings may have changed
            break;
        }
        vTaskDelay(sec_to_ticks(params.interval_sec));
    }
    vTaskDelete(NULL);
}

/** Stops the task. The caller holds s_ctrl_lock. */
static void stop_locked(void)
{
    if (s_task == NULL) {
        return;
    }
    /* Never kill the task in the middle of a download/flash write. If no
     * check is running the task is sleeping and can be deleted right away;
     * otherwise ask it to exit once the current check is done. */
    if (xSemaphoreTake(s_check_lock, 0) == pdTRUE) {
        taskENTER_CRITICAL(&s_task_mux);
        TaskHandle_t task = s_task; // NULL if the task has just exited
        s_task = NULL;
        taskEXIT_CRITICAL(&s_task_mux);
        if (task != NULL) {
            vTaskDelete(task);
        }
        xSemaphoreGive(s_check_lock);
    } else {
        s_stop_requested = true;
    }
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
    xSemaphoreTake(s_ctrl_lock, portMAX_DELAY);
    stop_locked();

    /* A check is running if the task is still there. Keep the task: it picks
     * up the new settings once that check is done. */
    taskENTER_CRITICAL(&s_task_mux);
    s_params.update_prepare_cb = update_prepare_cb;
    s_params.interval_sec = interval_sec;
    s_stop_requested = false;
    bool running = s_task != NULL;
    taskEXIT_CRITICAL(&s_task_mux);

    esp_err_t err = ESP_OK;
    if (!running &&
        xTaskCreate(ota_check_task, "diy_ota", CONFIG_DIY_OTA_TASK_STACK_SIZE, NULL,
                    CONFIG_DIY_OTA_TASK_PRIORITY, &s_task) != pdPASS) {
        s_task = NULL;
        err = ESP_ERR_NO_MEM;
    }
    xSemaphoreGive(s_ctrl_lock);
    return err;
}

esp_err_t diy_ota_stop_periodic_check(void)
{
    if (s_conf == NULL) { // never set up, so nothing can be running
        return ESP_OK;
    }
    xSemaphoreTake(s_ctrl_lock, portMAX_DELAY);
    stop_locked();
    xSemaphoreGive(s_ctrl_lock);
    return ESP_OK;
}
