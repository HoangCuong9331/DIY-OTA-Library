/**
 * @file DIY-OTA.h
 * @brief DIY-OTA public interface for the Arduino (ESP32) framework.
 *
 * Thin C++ wrapper around the esp-idf diy_ota_* C API (see diy_ota.h).
 */
#pragma once

#include <Arduino.h>

/**
 * @brief DIY-OTA client for Arduino sketches.
 *
 * Usage:
 * @code
 * DIYOTA ota;
 *
 * void setup() {
 *   ota.setup("my-api-key", "my-model-name");
 *   ota.periodicCheck(3600); // check every hour
 * }
 * @endcode
 */
class DIYOTA {
public:
    DIYOTA();
    ~DIYOTA();

    /**
     * @brief Optional diagnostics hook.
     *
     * Runs the sketch's own health checks as part of the OTA decision flow.
     *
     * @return true  Diagnostics passed, it is safe to proceed.
     * @return false Diagnostics failed, the library should not proceed with OTA.
     */
    bool diyOtaDiagnose();

    /**
     * @brief Configure the OTA client. Must be called once before
     *        periodicCheck() or check().
     *
     * @param apiKey           API key used to authenticate with the
     *                         DIY-OTA server.
     * @param modelName        Device/model identifier reported to the
     *                         server.
     * @param serverPem        Optional root CA certificate (PEM) used to verify
     *                         the OTA server's TLS identity. Empty = trust the
     *                         public CAs built into the Arduino core.
     * @param secretPem        Optional RSA-3072 private key (PEM) used to
     *                         decrypt pre-encrypted firmware. Empty = plain.
     * @return true on success, false otherwise.
     */
    bool setup(const String &apiKey,
               const String &modelName,
               const String &serverPem = String(),
               const String &secretPem = String());

    /**
     * @brief Set how long to wait before installing a version again after it
     *        was rolled back. Call it before setup().
     *
     * Newer versions are installed without waiting.
     *
     * @param seconds Counted from the last start. 0 = the default, one day.
     *                1 = try again at every check.
     */
    void setRollbackRetry(uint32_t seconds);

    /**
     * @brief Start (or restart) periodic background OTA checks.
     *
     * @param interval Interval between checks, in seconds.
     * @return true on success, false otherwise.
     */
    bool periodicCheck(uint32_t interval);

    /**
     * @brief Perform a single, synchronous, on-demand OTA check.
     *
     * @return true if the check completed (whether or not an update was
     *         found/applied), false on error.
     */
    bool check();

private:
    DIYOTA(const DIYOTA &) = delete;
    DIYOTA &operator=(const DIYOTA &) = delete;

    bool _isSetup;
    uint32_t _rollbackRetry;
};
