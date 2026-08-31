/**
 * @file diy_ota.h
 * @brief DIY-OTA public interface for esp-idf (pure C).
 *
 * This header only declares the public API surface of the DIY-OTA
 * library for esp-idf based projects. Implementations live in diy_ota.c.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/**
 * @brief Optional diagnostics hook.
 *
 * Called by the library to let the application run its own health checks
 * (e.g. sensor sanity, connectivity) as part of the OTA decision flow.
 *
 * @return true  Diagnostics passed, it is safe to proceed.
 * @return false Diagnostics failed, the library should not proceed with OTA.
 */
typedef bool (*diy_ota_diagnose_cb_t)(void);

/**
 * @brief Update-prepare hook.
 *
 * Called by the library immediately before an available update is applied,
 * giving the application a chance to prepare for the upcoming restart
 * (e.g. flush logs, persist state, gracefully close connections).
 *
 * @return ESP_OK               Application is ready, proceed with the update.
 * @return (any other esp_err_t) Abort the update; the value is propagated
 *                               back to the caller of diy_ota_check() /
 *                               surfaced via the periodic-check logs.
 */
typedef esp_err_t (*diy_ota_update_prepare_cb_t)(void);

/**
 * @brief Initialize the DIY-OTA library.
 *
 * Must be called once before diy_ota_check() or diy_ota_periodic_check().
 *
 * @param api_key      API key used to authenticate with the DIY-OTA server.
 * @param model_name   Device/model identifier reported to the server.
 * @param cloud_pem    NUL-terminated PEM root certificate used to verify the
 *                     OTA/cloud server's TLS identity.
 * @param secret_pem   NUL-terminated PEM client certificate/key (or other
 *                     shared secret) used for client authentication.
 *                     Pass NULL your firmware will be sent & stored as plain 
 *                     text.
 * @param diagnose_cb  Optional diagnostics callback. Pass NULL to skip.
 *
 * @return ESP_OK on success.
 * @return ESP_ERR_INVALID_ARG if a required argument is missing/invalid.
 * @return ESP_ERR_INVALID_STATE if already initialized.
 */
esp_err_t diy_ota_setup(const char *api_key,
                         const char *model_name,
                         const char *cloud_pem,
                         const char *secret_pem,
                         diy_ota_diagnose_cb_t diagnose_cb);

/**
 * @brief Start (or restart) periodic background OTA checks.
 *
 * Spawns/reconfigures an internal task that calls the equivalent of
 * diy_ota_check() every @p interval_sec seconds until the device restarts.
 *
 * @param interval_sec       Interval between checks, in seconds. Must be > 0.
 * @param update_prepare_cb  Optional callback invoked before applying an
 *                           update found during a periodic check. Pass NULL
 *                           to apply updates immediately with no hook.
 *
 * @return ESP_OK on success (background checking is now active).
 * @return ESP_ERR_INVALID_ARG if interval_sec is 0.
 * @return ESP_ERR_INVALID_STATE if diy_ota_setup() has not been called.
 */
esp_err_t diy_ota_periodic_check(uint32_t interval_sec,
                                  diy_ota_update_prepare_cb_t update_prepare_cb);

/**
 * @brief Perform a single, synchronous, on-demand OTA check.
 *
 * Contacts the DIY-OTA server, and if a newer version is available,
 * downloads and applies it (subject to @p update_prepare_cb approval).
 *
 * @param update_prepare_cb  Optional callback invoked before applying an
 *                           update found by this check. Pass NULL to apply
 *                           updates immediately with no hook.
 *
 * @return ESP_OK if the check completed (whether or not an update was found).
 * @return ESP_ERR_INVALID_STATE if diy_ota_setup() has not been called.
 * @return ESP_FAIL / other esp_err_t on network, server, or update errors.
 */
esp_err_t diy_ota_check(diy_ota_update_prepare_cb_t update_prepare_cb);