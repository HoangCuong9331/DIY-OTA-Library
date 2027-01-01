/**
 * @file DIY-OTA.cpp
 * @brief DIY-OTA Arduino implementation (wraps diy_ota.*).
 *
 * To run custom diagnostics after an update, define
 *   extern "C" bool diy_ota_diagnose(void) { ... }
 * in the sketch; it overrides the library's weak default.
 */
#include "DIY-OTA.h"
#include "diy_ota.h"

DIYOTA::DIYOTA()
    : _isSetup(false), _rollbackRetry(0)
{
}

DIYOTA::~DIYOTA()
{
}

bool DIYOTA::diyOtaDiagnose()
{
    return diy_ota_diagnose();
}

bool DIYOTA::setup(const String &apiKey,
                   const String &modelName,
                   const String &serverPem,
                   const String &secretPem)
{
    ota_setup_config_t config = {};
    config.api_key = apiKey.c_str();
    config.model_name = modelName.c_str();
    config.cloud_pem = serverPem.length() > 0 ? serverPem.c_str() : nullptr;
    config.secret_pem = secretPem.length() > 0 ? secretPem.c_str() : nullptr;

    config.rollback_retry_sec = _rollbackRetry;

    // diy_ota_setup copies every string, so the Strings may go out of scope.
    esp_err_t err = diy_ota_setup(&config);
    _isSetup = (err == ESP_OK);
    return _isSetup;
}

void DIYOTA::setRollbackRetry(uint32_t seconds)
{
    _rollbackRetry = seconds;
}

bool DIYOTA::periodicCheck(uint32_t interval)
{
    if (!_isSetup) {
        return false;
    }
    return diy_ota_periodic_check(interval, nullptr) == ESP_OK;
}

bool DIYOTA::check()
{
    if (!_isSetup) {
        return false;
    }
    return diy_ota_check(nullptr) == ESP_OK;
}
