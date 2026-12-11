#include <DIY-OTA.h>

static const char *SERVER_PEM =
    "-----BEGIN CERTIFICATE-----\n"
    "...\n"
    "-----END CERTIFICATE-----\n";

DIYOTA ota;

// Optional: return false to block an OTA update from proceeding.
bool myDiagnose() {
    // e.g. check that a critical sensor is responding, battery is ok, etc.
    return true;
}

void setup() {
    Serial.begin(115200);

    // Wi-Fi connection setup goes here (omitted for brevity).

    ota.setup("my-api-key", "my-model-name", SERVER_PEM, myDiagnose);
    ota.periodicCheck(3600); // check for updates every hour
}

void loop() {
    // Optionally trigger an on-demand check, e.g. from a button press.
    // if (buttonPressed()) {
    //     ota.check();
    // }
}
