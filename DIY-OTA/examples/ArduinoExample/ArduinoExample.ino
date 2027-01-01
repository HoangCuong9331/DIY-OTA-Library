// DIY-OTA in the Arduino IDE. Fill in secrets.h first.
// For each update, raise FW_VERSION in version.h.
#include <WiFi.h>
#include <DIY-OTA.h>
#include "secrets.h"
#include "version.h"

// ota.check() runs in setup() here, and HTTPS needs a larger stack.
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

DIYOTA ota;

// Lets the library decide whether a new update works. Without this, the
// Arduino core accepts every update before setup() runs.
extern "C" bool verifyRollbackLater() { return true; }

// Runs once, inside ota.setup(), on the first start after an update. Returning
// false goes back to the previous version. An update that can't join Wi-Fi
// could never be replaced over the air, so don't keep it.
extern "C" bool diy_ota_diagnose(void) {
    return WiFi.status() == WL_CONNECTED;
}

void setup() {
    Serial.begin(115200);
    Serial.printf("Hello from version %s\n", FW_VERSION);

    // Wait up to 30 seconds. Don't wait forever, or a bad update is never undone.
    WiFi.begin(WIFI_NAME, WIFI_PASSWORD);
    for (int i = 0; i < 60 && WiFi.status() != WL_CONNECTED; i++) {
        delay(500);
    }
    Serial.println(WiFi.status() == WL_CONNECTED ? "Wi-Fi connected" : "No Wi-Fi yet");

    // Call this on every boot, after trying Wi-Fi. It confirms a new update.
    if (!ota.setup(DEVICE_KEY, MODEL_NAME)) {
        Serial.println("OTA setup failed");
        return;
    }

    // Check now. If there is an update, this installs it and restarts.
    Serial.println(ota.check() ? "Update check finished" : "Update check failed");

    // Then check every 5 minutes. Use hours in a real product.
    ota.periodicCheck(5 * 60);
}

void loop() {
    // Your own code. Update checks run in the background.
    delay(1000);
}
