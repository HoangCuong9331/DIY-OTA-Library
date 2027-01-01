/**
 * @file diy_ota.h
 * @brief DIY-OTA public interface for esp-idf (pure C).
 *
 * Talks to the ota-distribute server:
 *   GET {server}/api/v2/firmware?model=<model>                (Bearer device key)
 *   GET {server}/api/v2/firmware/download/<model>/<version>   (Bearer device key)
 * then downloads the signed URL with esp_https_ota. When a secret_pem (RSA-3072
 * private key) is configured, images produced by esp_enc_img_gen.py
 * (espressif/esp_encrypted_img) are decrypted on the fly.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Update-prepare hook.
 *
 * Called immediately before an available update is downloaded and applied,
 * giving the application a chance to prepare for the upcoming restart
 * (flush logs, persist state, close connections).
 *
 * @return ESP_OK to proceed; any other value aborts the update and is
 *         returned by diy_ota_check().
 */
typedef esp_err_t (*diy_ota_update_prepare_cb_t)(void);

/**
 * @brief Called after a new image was written and set as boot partition.
 *
 * When NULL the library calls esp_restart() itself. Set it when the
 * application wants to restart on its own terms (e.g. raise a flag that the
 * main loop handles).
 */
typedef void (*diy_ota_update_done_cb_t)(void);

/**
 * @brief Called when an update could not be downloaded or installed after the
 *        update-prepare hook agreed to it.
 *
 * The device keeps running the current version. Undo here what the prepare
 * hook did, such as switching something off.
 */
typedef void (*diy_ota_update_failed_cb_t)(esp_err_t err);

typedef struct {
    /** Server base URL, e.g. "https://ota.example.com:8443". NULL → CONFIG_DIY_OTA_SERVER_URL. */
    const char *server_url;
    /** Device key of the model (shown once in the DIY Manager app). Required. */
    const char *api_key;
    /** Model name registered on the server, e.g. "Li3001". Required. */
    const char *model_name;
    /**
     * NUL-terminated PEM certificate(s) used to verify the server's TLS
     * identity. NULL → any public CA in the esp-idf certificate bundle is
     * trusted (needs CONFIG_MBEDTLS_CERTIFICATE_BUNDLE=y).
     */
    const char *cloud_pem;
    /**
     * NUL-terminated PEM RSA-3072 private key used to decrypt pre-encrypted
     * firmware. NULL → firmware is expected as a plain image.
     * Requires CONFIG_ESP_HTTPS_OTA_DECRYPT_CB=y.
     */
    const char *secret_pem;
    /** Optional, see diy_ota_update_done_cb_t. */
    diy_ota_update_done_cb_t update_done_cb;
    /** Optional, see diy_ota_update_failed_cb_t. */
    diy_ota_update_failed_cb_t update_failed_cb;
    /**
     * Seconds to wait before installing a version again after it was rolled
     * back. Counted from the last start. A different, newer version is
     * installed without waiting. 0 → CONFIG_DIY_OTA_ROLLBACK_RETRY_SEC (one
     * day). Use 1 to try again at every check.
     */
    uint32_t rollback_retry_sec;
} ota_setup_config_t;

/**
 * @brief Run diagnostics for a freshly updated image.
 *
 * Weak default returns true. Override it in the application to run health
 * checks; it is called by diy_ota_setup() when the running image is still
 * pending verification. false rolls back to the previous image and reboots.
 */
bool diy_ota_diagnose(void);

/**
 * @brief Initialize the DIY-OTA library.
 *
 * Copies the configuration and confirms (or rolls back) a freshly updated
 * image using diy_ota_diagnose(). Must be called once before
 * diy_ota_check() or diy_ota_periodic_check().
 *
 * @return ESP_OK on success.
 * @return ESP_ERR_INVALID_ARG if a required field is missing, or secret_pem is
 *         not an RSA-3072 private key.
 * @return ESP_ERR_INVALID_STATE if already initialized.
 * @return ESP_ERR_NOT_SUPPORTED if secret_pem is set but
 *         CONFIG_ESP_HTTPS_OTA_DECRYPT_CB is disabled, or cloud_pem is NULL
 *         but CONFIG_MBEDTLS_CERTIFICATE_BUNDLE is disabled.
 * @return ESP_ERR_NO_MEM on allocation failure.
 */
esp_err_t diy_ota_setup(const ota_setup_config_t *config);

/**
 * @brief Start (or restart) periodic background OTA checks.
 *
 * Spawns a task that waits CONFIG_DIY_OTA_INITIAL_DELAY_SEC, then calls the
 * equivalent of diy_ota_check() every @p interval_sec seconds. If a check is
 * running, the new settings apply once it and any current wait are over.
 *
 * @return ESP_OK on success.
 * @return ESP_ERR_NO_MEM if the task could not be created.
 * @return ESP_ERR_INVALID_ARG if interval_sec is 0.
 * @return ESP_ERR_INVALID_STATE if diy_ota_setup() has not been called.
 */
esp_err_t diy_ota_periodic_check(uint32_t interval_sec,
                                  diy_ota_update_prepare_cb_t update_prepare_cb);

/**
 * @brief Stop periodic checks started with diy_ota_periodic_check().
 *
 * An update that is already downloading is allowed to finish.
 */
esp_err_t diy_ota_stop_periodic_check(void);

/**
 * @brief Perform a single, synchronous, on-demand OTA check.
 *
 * If the server has a newer version than the running app, calls
 * @p update_prepare_cb, downloads and applies it, then restarts (or calls
 * update_done_cb).
 *
 * Blocks for the whole download. Call it from a task with a stack of at least
 * 8192 bytes, not from app_main() with its default stack.
 *
 * @return ESP_OK if the check completed (whether or not an update was found).
 * @return ESP_ERR_INVALID_STATE if diy_ota_setup() has not been called.
 * @return ESP_ERR_NOT_FINISHED if another check is running. Nothing was
 *         checked, and @p update_prepare_cb will not be called.
 * @return ESP_ERR_NOT_SUPPORTED if the app can't read its own flash correctly,
 *         usually because it was built for another flash mode than the
 *         bootloader. Nothing was checked.
 * @return ESP_ERR_NOT_FOUND if the server has no model with this name.
 * @return ESP_ERR_INVALID_RESPONSE for unexpected server responses.
 * @return other esp_err_t on network, TLS, decrypt or flash errors.
 */
esp_err_t diy_ota_check(diy_ota_update_prepare_cb_t update_prepare_cb);

#ifdef __cplusplus
}
#endif
