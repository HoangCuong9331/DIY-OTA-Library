/**
 * @file DIY-OTA.cpp
 * @brief DIY-OTA Arduino implementation stub.
 *
 */
#include "DIY-OTA.h"
#include "diy_ota.h"

static DiyOtaDiagnoseCallback s_diagnoseCallback = nullptr;

static bool diagnoseTrampoline()
{
    if (s_diagnoseCallback != nullptr) {
        return s_diagnoseCallback();
    }
    return true;
}

DIYOTA::DIYOTA()
    : _diagnoseCallback(nullptr), _isSetup(false)
{
}

DIYOTA::~DIYOTA()
{
    if (s_diagnoseCallback == _diagnoseCallback) {
        s_diagnoseCallback = nullptr;
    }
}

bool DIYOTA::setup(const String &apiKey,
                    const String &modelName,
                    const String &serverPem,
                    DiyOtaDiagnoseCallback diagnoseCallback)
{
    _diagnoseCallback = diagnoseCallback;
    s_diagnoseCallback = diagnoseCallback;

    esp_err_t err = diy_ota_setup(apiKey.c_str(),
                                   modelName.c_str(),
                                   serverPem.c_str(),
                                   nullptr, // secretPem: not exposed in the Arduino API
                                   diagnoseCallback != nullptr ? diagnoseTrampoline : nullptr);

    _isSetup = (err == ESP_OK);
    return _isSetup;
}

bool DIYOTA::periodicCheck(uint32_t interval)
{
    if (!_isSetup) {
        return false;
    }

    // TODO: expose an update-prepare hook on the Arduino API if/when needed;
    // for now the periodic checker applies updates with no prepare hook.
    esp_err_t err = diy_ota_periodic_check(interval, nullptr);
    return err == ESP_OK;
}

bool DIYOTA::check()
{
    if (!_isSetup) {
        return false;
    }

    esp_err_t err = diy_ota_check(nullptr);
    return err == ESP_OK;
}
