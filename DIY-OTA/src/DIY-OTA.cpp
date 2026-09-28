/**
 * @file DIY-OTA.cpp
 * @brief DIY-OTA Arduino implementation stub.
 *
 */
#include "DIY-OTA.h"
#include "diy_ota.h"

bool DIYOTA::diyOtaDiagnose() __attribute__((weak));

bool DIYOTA::diyOtaDiagnose() {
    return true;
}

static bool diagnoseTrampoline()
{
    if (s_diagnoseCallback != nullptr) {
        return s_diagnoseCallback();
    }
    return true;
}

DIYOTA::DIYOTA()
    : _isSetup(false)
{
}

DIYOTA::~DIYOTA()
{
}

bool DIYOTA::setup(const String &apiKey,
                    const String &modelName,
                    const String &serverPem)
{
    esp_err_t err = diy_ota_setup(apiKey.c_str(),
                                   modelName.c_str(),
                                   serverPem.c_str(),
                                   nullptr);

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
