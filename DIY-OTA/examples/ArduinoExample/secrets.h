#pragma once

// Fill these in, and keep your own copy of this file out of git.

#define WIFI_NAME     "YOUR_WIFI_NAME"
#define WIFI_PASSWORD "YOUR_WIFI_PASSWORD"

// From the DIY Manager app. Capital letters matter in the model name.
#define MODEL_NAME "MyDevice"
#define DEVICE_KEY "ouk_v1_YOUR_KEY"

// Paste the whole DIY Manager server certificate between the PEM markers.
static const char SERVER_CERT[] = R"PEM(
-----BEGIN CERTIFICATE-----
...
-----END CERTIFICATE-----
)PEM";
