/**
 * @file DIY-OTA.h
 * @brief DIY-OTA public interface for the Arduino (ESP32) framework.
 *
 * Thin C++ wrapper around the esp-idf diy_ota_* C API (see diy_ota.h).
 * This header only declares the public API surface; the implementation
 * lives in DIY-OTA.cpp.
 */
#pragma once

#include <Arduino.h>

/**
 * @brief Optional diagnostics hook.
 *
 * Called by the library to let the sketch run its own health checks as
 * part of the OTA decision flow.
 *
 * @return true  Diagnostics passed, it is safe to proceed.
 * @return false Diagnostics failed, the library should not proceed with OTA.
 */
typedef bool (*DiyOtaDiagnoseCallback)();

/**
 * @brief DIY-OTA client for Arduino sketches.
 *
 * Usage:
 * @code
 * DIYOTA ota;
 *
 * void setup() {
 *   ota.setup("my-api-key", "my-model-name", server_root_ca_pem);
 *   ota.periodicCheck(3600); // check every hour
 * }
 * @endcode
 */
class DIYOTA {
public:
    DIYOTA();
    ~DIYOTA();

    /**
     * @brief Configure the OTA client. Must be called once before
     *        periodicCheck() or check().
     *
     * @param apiKey           API key used to authenticate with the
     *                         DIY-OTA server.
     * @param modelName        Device/model identifier reported to the
     *                         server.
     * @param serverPem        Root CA certificate (PEM) used to verify the
     *                         OTA server's TLS identity.
     * @param diagnoseCallback Optional diagnostics callback, taking no
     *                         arguments and returning a bool. Defaults to
     *                         none.
     * @return true on success, false otherwise.
     */
    bool setup(const String &apiKey,
               const String &modelName,
               const String &serverPem,
               DiyOtaDiagnoseCallback diagnoseCallback = nullptr);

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

    DiyOtaDiagnoseCallback _diagnoseCallback;
    bool _isSetup;
};
