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

// Optional: runs once, inside ota.setup(), on the first start after an update.
// Return false to go back to the previous version.
extern "C" bool diy_ota_diagnose(void) {
    // e.g. check that a critical sensor is responding.
    return true;
}

void setup() {
    Serial.begin(115200);
    Serial.printf("Hello from version %s\n", FW_VERSION);

    // Call this on every boot. It also confirms a newly installed update.
    if (!ota.setup(DEVICE_KEY, MODEL_NAME, SERVER_CERT)) {
        Serial.println("OTA setup failed");
        return;
    }

    WiFi.begin(WIFI_NAME, WIFI_PASSWORD);
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
    }
    Serial.println("Wi-Fi connected");

    // Check now. If there is an update, this installs it and restarts.
    Serial.println(ota.check() ? "Update check finished" : "Update check failed");

    // Then check every 5 minutes. Use hours in a real product.
    ota.periodicCheck(5 * 60);
}

void loop() {
    // Your own code. Update checks run in the background.
    delay(1000);
}
