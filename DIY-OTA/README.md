# DIY-OTA

OTA-update client for ESP32 devices served by the **ota-distribute** server
(DIY Manager). Implemented on esp-idf and exposed through two interfaces:

- **esp-idf (C)**: `diy_ota_setup`, `diy_ota_periodic_check`,
  `diy_ota_stop_periodic_check`, `diy_ota_check`
- **Arduino (C++)**: the `DIYOTA` class: `setup`, `periodicCheck`, `check`

## How it works

1. `GET {server}/api/v2/firmware?model=<model>` with `Authorization: Bearer <device key>`
   returns the latest version for the model.
2. If it is newer than the running app (`MAJOR.MINOR.PATCH`), it asks
   `GET {server}/api/v2/firmware/download/<model>/<version>` for a short-lived
   signed URL.
3. Your `update_prepare_cb` runs, then the image is downloaded with
   `esp_https_ota`. With a `secret_pem`, images encrypted with
   `esp_enc_img_gen.py` (espressif/esp_encrypted_img, RSA-3072) are decrypted on
   the fly.
4. The device restarts (or `update_done_cb` is called). On the next boot,
   `diy_ota_setup()` runs `diy_ota_diagnose()` and marks the image valid, or
   rolls back. Enable `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` for this.

The device key is created per model in the DIY Manager app (Manage → Add
model) and is shown once.

## Install (esp-idf)

In your `main/idf_component.yml`:

```yaml
dependencies:
  diy_ota:
    git: https://github.com/HoangCuong9331/DIY-OTA-Library.git
    path: DIY-OTA
    version: "0.0.4"   # a tag or commit
```

For encrypted firmware also set `CONFIG_ESP_HTTPS_OTA_DECRYPT_CB=y`.

## esp-idf usage

```c
#include "diy_ota.h"

bool diy_ota_diagnose(void) { return my_self_test(); } // optional override

const ota_setup_config_t cfg = {
    .server_url = NULL,          // CONFIG_DIY_OTA_SERVER_URL
    .api_key = device_key,       // ouk_v1_...
    .model_name = "Li3001",
    .cloud_pem = NULL,             // NULL: trust the esp-idf CA bundle
    .secret_pem = rsa_private_pem, // NULL for plain firmware
    .update_done_cb = NULL,        // NULL: esp_restart() after install
};
ESP_ERROR_CHECK(diy_ota_setup(&cfg));
ESP_ERROR_CHECK(diy_ota_periodic_check(6 * 3600, my_update_prepare_cb));
// diy_ota_stop_periodic_check();  // e.g. while the device is busy
// diy_ota_check(my_update_prepare_cb); // one-off check
```

## Encrypting a build

Add `ota_rsa_private.pem` and `build/` to `.gitignore`. Then make the key pair
once. Running the first command again replaces the key:

```bash
openssl genrsa -out main/ota_rsa_private.pem 3072
openssl rsa -in main/ota_rsa_private.pem -pubout -out ota_rsa_public.pem
```

Encrypt each build, in an ESP-IDF terminal:

```bash
python managed_components/espressif__esp_encrypted_img/tools/esp_enc_img_gen.py \
    encrypt build/app.bin ota_rsa_public.pem app_secure.bin
```

Embed `ota_rsa_private.pem` in the firmware (protect it with flash
encryption), upload `app_secure.bin` from the DIY Manager app, and import
`ota_rsa_public.pem` when you create the model. Never upload or share the
unencrypted `app.bin`, because it contains the private key. The
[main guide](https://github.com/HoangCuong9331/DIY-OTA-Library#encrypt-your-firmware)
explains each step.

## Kconfig (menuconfig → DIY-OTA)

| Option | Default |
|---|---|
| `DIY_OTA_SERVER_URL` | `https://piruka.ddns.net:9443` |
| `DIY_OTA_INITIAL_DELAY_SEC` | 60 |
| `DIY_OTA_HTTP_TIMEOUT_MS` | 10000 |
| `DIY_OTA_ROLLBACK_RETRY_SEC` | 86400 |
| `DIY_OTA_TASK_STACK_SIZE` | 8192 |
| `DIY_OTA_TASK_PRIORITY` | 5 |

## Arduino usage

Start from `examples/ArduinoExample`, not from an empty sketch. Updates need its
`app_version.c` and `verifyRollbackLater()` as well as the `DIYOTA` class. The
[main guide](https://github.com/HoangCuong9331/DIY-OTA-Library#in-the-arduino-ide)
explains each step.

## Layout

```
DIY-OTA/
├── CMakeLists.txt      esp-idf component build file
├── Kconfig             menuconfig options
├── idf_component.yml   esp-idf component manifest
├── library.properties  Arduino library manifest
├── library.json        PlatformIO library manifest
├── src/
│   ├── diy_ota.h / diy_ota.c     esp-idf C API
│   └── DIY-OTA.h / DIY-OTA.cpp   Arduino C++ wrapper
└── examples/
    ├── ArduinoExample/ArduinoExample.ino
    └── esp-idf-example/
```
