# DIY-OTA

Update your ESP32 devices over Wi-Fi. Add this library to your project and flash it once over USB. After that, you upload each new build from the DIY Manager app on your iPhone, and your devices download and install it themselves.

This guide is for anyone building with an ESP32, from a first hobby board to a small product run. You don't need to have used OTA (over-the-air) updates before.

**Your first update**

1. [What you need](#1-what-you-need)
2. [Create a model in the app](#2-create-a-model-in-the-app)
3. [Prepare your project](#3-prepare-your-project)
4. Add the library: [ESP-IDF](#4a-esp-idf) or [Arduino](#4b-arduino)
5. [Upload an update](#5-upload-an-update)
6. [Check that it worked](#6-check-that-it-worked)

**Going further**

- [Agent mode](#agent-mode): let your coding agent do the setup
- [Every later release](#every-later-release)
- [Library settings](#library-settings)
- [Encrypt your firmware](#encrypt-your-firmware)
- [Recover from a bad update](#recover-from-a-bad-update)
- [Keys and certificates](#keys-and-certificates)
- [Limits](#limits)
- [Troubleshooting](#troubleshooting)

## Agent mode

If you use a coding agent such as Claude Code, Codex or Cursor, it can add the library for you. [AGENTS.md](AGENTS.md) has the instructions it needs. Open your firmware project in the agent and paste this:

```text
Add DIY-OTA over-the-air updates to this ESP32 project.
First read and follow this guide:
https://raw.githubusercontent.com/HoangCuong9331/DIY-OTA-Library/main/AGENTS.md
My model name is: MyDevice
My device key is saved in main/device_key.txt (secrets.h for an Arduino IDE sketch).
Encrypted model: no
Ask me before you flash a board.
```

Do steps [1](#1-what-you-need) and [2](#2-create-a-model-in-the-app) yourself first, because they happen in the app. Save the key in the file yourself instead of pasting it into the chat. You also upload each update yourself.

## How an update reaches your device

1. You upload a `.bin` file to a **model** in the app. A model is one type of hardware, and every device of that type shares it.
2. Each device asks the server for the newest version of its model, on a schedule you choose.
3. If that version is higher than the one it is running, the device downloads it, installs it and restarts.

Every device of a model gets the same newest version. You can't target one device or release to a percentage of them. To try a build first, create a second model such as `MyDevice-test` and use it for your test devices.

## 1. What you need

- An ESP32-family board with Wi-Fi and at least 4 MB of flash.
- One of these to build with: ESP-IDF 5.1 or a later 5.x release, or the Arduino IDE.
- The DIY Manager app on your iPhone, and an Apple or Google account to sign in with.

You don't need a server certificate file. Your device checks the server with the public certificates built into ESP-IDF and the Arduino core.

## 2. Create a model in the app

1. Open the **Profile** tab and tap **Sign in**. The **Manage** tab appears once you are signed in.
2. Open **Manage** and tap **Add model**.
3. Enter a name of 2–32 letters, digits, `_` or `-`. Names are unique across all DIY Manager users, so a common name may be taken.
4. Choose your chip. Leave **Encrypted firmware** off, unless you want encryption. It can't be switched on later for the same model, so if this product needs it, [create a key pair](#encrypt-your-firmware) now and turn it on.
5. Tap **Create model**, then copy the **device key**. It starts with `ouk_v1_`.

> **Save the device key now.** It is shown only once. If you lose it you must generate a new one, and devices using the old key stop receiving updates.

## 3. Prepare your project

**Using the Arduino IDE?** Skip this step and go to [Arduino](#in-the-arduino-ide).

Every project built with ESP-IDF needs these files. To add OTA to a project you already have, make the same changes to your own files.

```text
my_device/
├── CMakeLists.txt
├── partitions.csv
├── sdkconfig.defaults
└── main/
    ├── CMakeLists.txt
    ├── idf_component.yml
    ├── main.c              (main.cpp for Arduino code)
    └── device_key.txt
```

### Set the version number

Set `PROJECT_VER` in the top-level `CMakeLists.txt`, before the `project()` line:

```cmake
cmake_minimum_required(VERSION 3.16)
set(PROJECT_VER "1.0.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(my_device)
```

Use three numbers with no `v` in front. The device reads `v1.2.3` as `0.0.0`, and updates will fail.

### Make room for two copies of the app

An OTA update never overwrites the running app. The flash holds two app slots, `ota_0` and `ota_1`. The device runs from one, writes the new version to the other, then switches. A small `otadata` partition records which slot to boot.

For a 4 MB board, create `partitions.csv` with two slots of 1.9 MB each:

```csv
# Name,   Type, SubType, Offset,   Size
nvs,      data, nvs,     0x9000,   0x4000
otadata,  data, ota,     0xd000,   0x2000
phy_init, data, phy,     0xf000,   0x1000
ota_0,    app,  ota_0,   0x10000,  0x1F0000
ota_1,    app,  ota_1,   0x200000, 0x1F0000
```

This uses almost all of the flash. If you also need SPIFFS or LittleFS storage, make both app slots smaller by the same amount and add your partition at the end.

> **Decide this before you ship.** The partition table and bootloader can only be changed over USB, not by an update from DIY Manager.

### Add the device key

Save your device key without a line break at the end.

On macOS or Linux:

```bash
printf '%s' 'ouk_v1_YOUR_KEY' > main/device_key.txt
```

In Windows PowerShell:

```powershell
Set-Content -NoNewline -Encoding ascii main/device_key.txt 'ouk_v1_YOUR_KEY'
```

Add `main/device_key.txt` and `build/` to `.gitignore` so the key stays out of your repository. Your builds contain it too. Add `sdkconfig` too if you set your Wi-Fi password in menuconfig, because it is saved there.

Now continue with [ESP-IDF](#4a-esp-idf) or [Arduino with ESP-IDF](#with-esp-idf).

## 4a. ESP-IDF

### Add the library

Create `main/idf_component.yml`. ESP-IDF downloads the library on the next build.

```yaml
dependencies:
  diy_ota:
    git: https://github.com/HoangCuong9331/DIY-OTA-Library.git
    path: DIY-OTA
    version: "0.0.4"
  # Wi-Fi helper for this example. Leave it out if you have your own Wi-Fi code.
  protocol_examples_common:
    path: ${IDF_PATH}/examples/common_components/protocol_examples_common
```

### Configure the project

Create `sdkconfig.defaults`:

```ini
CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y
CONFIG_PARTITION_TABLE_CUSTOM=y
CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions.csv"
CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y
```

The last line lets the device return to the old version if [an update is broken](#recover-from-a-bad-update).

If your project already has an `sdkconfig` file, these defaults won't replace its values. Change them in `idf.py menuconfig` instead. Press `/` there to search for an option by name, without the `CONFIG_` prefix.

Embed the key in `main/CMakeLists.txt`:

```cmake
idf_component_register(SRCS "main.c"
                       INCLUDE_DIRS "."
                       EMBED_TXTFILES "device_key.txt")
```

### Write the code

This is a complete `main/main.c`. Replace `MyDevice` with your exact model name. Capital letters matter.

```c
#include "diy_ota.h"
#include "esp_app_desc.h"
#include "esp_err.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "protocol_examples_common.h"

// ESP-IDF names embedded files _binary_<file name>_start.
extern const char device_key[] asm("_binary_device_key_txt_start");

void app_main(void)
{
    ESP_LOGI("app", "Hello from version %s", esp_app_get_description()->version);

    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    const ota_setup_config_t config = {
        .api_key    = device_key,
        .model_name = "MyDevice",
    };
    // Joins the Wi-Fi network you set in menuconfig. If it can't, the device
    // restarts, which undoes an update that has not been confirmed yet.
    ESP_ERROR_CHECK(example_connect());

    // Call this on every boot, after Wi-Fi. It confirms a new update.
    ESP_ERROR_CHECK(diy_ota_setup(&config));

    // Check every 5 minutes while testing. Use hours in a real product.
    ESP_ERROR_CHECK(diy_ota_periodic_check(5 * 60, NULL));
}
```

Checks run in their own FreeRTOS task, so your code carries on as usual. The first one is 60 seconds after you call `diy_ota_periodic_check()`.

### Flash once over USB

Set the chip on your board:

```bash
idf.py set-target esp32c3
```

Open the settings and enter your Wi-Fi name and password under **Example Connection Configuration**:

```bash
idf.py menuconfig
```

Build, flash and open the serial log:

```bash
idf.py build flash monitor
```

Then [check the first log message](#check-the-first-log-message).

## 4b. Arduino

Choose how you build your sketch:

- [In the Arduino IDE](#in-the-arduino-ide): the simplest way. It can't use [encrypted firmware](#encrypt-your-firmware).
- [With ESP-IDF](#with-esp-idf): keep `setup()` and `loop()`, but build with ESP-IDF. Choose this if you need encryption or menuconfig.

### In the Arduino IDE

An update from an Arduino sketch has been tested on an ESP32-C3 with Espressif's **esp32** boards package 3.3.11. Use that version or a later 3.x release.

#### Add the library

1. In the Arduino IDE, open **Boards Manager** and install **esp32** by Espressif Systems.
2. On this library's GitHub page, choose **Code → Download ZIP**, and unzip it.
3. Copy the `DIY-OTA` folder from inside it to the `libraries` folder of your sketchbook, usually `Documents/Arduino/libraries`. The IDE's **Add .ZIP Library** doesn't work with this download, because the library is in a subfolder.
4. Restart the IDE.

#### Set up the sketch

Open **File → Examples → DIY-OTA → ArduinoExample** and save it under a new name. It has four files:

| File | What to do |
|---|---|
| `secrets.h` | Enter your Wi-Fi details, model name and device key. Keep this file out of git. |
| `version.h` | Set `FW_VERSION`. Start with `1.0.0`, and raise it for every update. |
| `app_version.c` | Leave it as it is. It puts `FW_VERSION` into the firmware file. |
| `ArduinoExample.ino` | Add your own code. |

To add OTA to a sketch you already have, copy the first three files into its folder, then copy the OTA parts of the `.ino`. Keep these two:

- **`app_version.c`**: without it, your sketch has no version the library can use, and the device rejects every update.
- **`verifyRollbackLater()`**: without it, the Arduino core accepts every update before your sketch runs, so a bad one can't be undone.

#### Flash once over USB

1. In the **Tools** menu, choose your board and port.
2. Set **Partition Scheme** to **Minimal SPIFFS (1.9MB APP with OTA/190KB SPIFFS)**. Any scheme you use must say **with OTA**.
3. If your board's USB port is wired straight to the chip, as on many ESP32-C3 boards, set **USB CDC On Boot** to **Enabled**. Otherwise you may see no serial output.
4. Click **Upload**, then open the **Serial Monitor** at 115200 baud.

You should see:

```text
Hello from version 1.0.0
Wi-Fi connected
Update check finished
```

`Update check finished` also appears when nothing has been uploaded yet.

`Update check failed` means the device couldn't reach the server, the server refused its key or model name, or a downloaded update was rejected. The line above it, starting with `E` and containing `diy_ota:`, gives the reason. Look it up under [In the device log](#in-the-device-log).

Only the library's error messages appear in the Arduino IDE. The boards package leaves out its information messages, shown later in this guide.

Now [upload an update](#5-upload-an-update).

### With ESP-IDF

This uses Espressif's [Arduino as an ESP-IDF component](https://docs.espressif.com/projects/arduino-esp32/en/latest/esp-idf_component.html). First complete [step 3](#3-prepare-your-project). Use the `diy_ota_…` functions below, not the `DIYOTA` class, which this kind of build does not include.

#### Add the library

Create `main/idf_component.yml`. ESP-IDF downloads both the library and the Arduino core on the next build.

```yaml
dependencies:
  espressif/arduino-esp32: "^4.0.0"
  diy_ota:
    git: https://github.com/HoangCuong9331/DIY-OTA-Library.git
    path: DIY-OTA
    version: "0.0.4"
```

Each Arduino core version works with particular ESP-IDF versions. Version 4.0.0 works with ESP-IDF 5.5. For an older ESP-IDF, choose a matching core version from Espressif's page above.

#### Configure the project

Create `sdkconfig.defaults`:

```ini
CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y
CONFIG_PARTITION_TABLE_CUSTOM=y
CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions.csv"
CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y
CONFIG_AUTOSTART_ARDUINO=y
CONFIG_FREERTOS_HZ=1000
```

Embed the key in `main/CMakeLists.txt`:

```cmake
idf_component_register(SRCS "main.cpp"
                       INCLUDE_DIRS "."
                       EMBED_TXTFILES "device_key.txt")
```

#### Write the code

This is a complete `main/main.cpp`. Replace the Wi-Fi details and use your exact model name. Capital letters matter.

```cpp
#include <Arduino.h>
#include <WiFi.h>
#include "diy_ota.h"
#include "esp_app_desc.h"

// ESP-IDF names embedded files _binary_<file name>_start.
extern const char device_key[] asm("_binary_device_key_txt_start");

// Lets diy_ota_setup() decide whether a new update works. Without this,
// the Arduino core accepts every update before setup() runs.
extern "C" bool verifyRollbackLater() { return true; }

// Runs inside diy_ota_setup() on the first start after an update. Returning
// false goes back to the previous version.
extern "C" bool diy_ota_diagnose(void) { return WiFi.status() == WL_CONNECTED; }

void setup()
{
    Serial.begin(115200);
    Serial.printf("Hello from version %s\n", esp_app_get_description()->version);

    // Wait up to 30 seconds. Don't wait forever, or a bad update is never undone.
    WiFi.begin("YOUR_WIFI_NAME", "YOUR_WIFI_PASSWORD");
    for (int i = 0; i < 60 && WiFi.status() != WL_CONNECTED; i++) {
        delay(500);
    }

    ota_setup_config_t config = {};
    config.api_key    = device_key;
    config.model_name = "MyDevice";
    // Call this on every boot, after trying Wi-Fi. It confirms a new update.
    ESP_ERROR_CHECK(diy_ota_setup(&config));

    // Check every 5 minutes while testing. Use hours in a real product.
    ESP_ERROR_CHECK(diy_ota_periodic_check(5 * 60, NULL));
}

void loop()
{
    // Your own code. Update checks run in the background.
    delay(1000);
}
```

The first check is 60 seconds after you call `diy_ota_periodic_check()`.

#### Flash once over USB

Set the chip on your board, then build, flash and open the serial log:

```bash
idf.py set-target esp32c3
```

```bash
idf.py build flash monitor
```

## Check the first log message

This is for projects built with ESP-IDF. About a minute after the device joins Wi-Fi, look for this line. The number in brackets is milliseconds since boot, and yours will differ.

```text
I (64210) diy_ota: No firmware published for MyDevice yet
```

The device reached the server, and the server accepted its key and model name. If you see an error instead, go to [Troubleshooting](#troubleshooting).

## 5. Upload an update

1. Raise the version to `1.0.1`. Change something you can see too, such as an LED pattern.
2. Build the new version, but don't flash it:

   | | Set the version in | Build with | File to upload |
   |---|---|---|---|
   | **ESP-IDF** | `PROJECT_VER` in `CMakeLists.txt` | `idf.py build` | `build/my_device.bin`, named after your project |
   | **Arduino IDE** | `FW_VERSION` in `version.h` | **Sketch → Export Compiled Binary** | The file ending in `.ino.bin`, in the `build` folder inside your sketch folder |

   **For an encrypted model, don't use that file**, because it contains your private key. [Encrypt it](#encrypt-each-build-before-uploading) and use only the `_secure.bin` file.

3. Send the file to your iPhone, for example with AirDrop or iCloud Drive. Don't use a bootloader, partitions or merged file.
4. Open the file in DIY Manager from the share sheet. You can also open your model in the app, tap **Add firmware** and choose the file.
5. Choose the model if asked, and check that the version is `1.0.1`. It must match the version you built.
6. Add a release note if you want one, then tap **Upload firmware**.

> **The upload is live immediately.** Devices can install it at their next check. An uploaded version can't be edited, replaced or deleted.

## 6. Check that it worked

Restart the device to avoid waiting for the next scheduled check, and watch its serial output.

In the Arduino IDE, the update has worked when the Serial Monitor shows `Hello from version 1.0.1`.

With ESP-IDF, run `idf.py monitor`:

```text
I (64180) diy_ota: Running 1.0.0, server has 1.0.1
I (81450) diy_ota: Update installed
I (81450) diy_ota: Restarting into 1.0.1
...
I (520) diy_ota: Diagnostics passed, marking image valid
```

Your own "Hello from version 1.0.1" line appears after the restart too. If the server has nothing newer, you see only the first line, with the same version twice.

The app shows which versions you have uploaded. It does not show which version each device is running.

## Every later release

1. Raise the version: `PROJECT_VER`, or `FW_VERSION` in the Arduino IDE.
2. Build, and test on a device you can reach over USB.
3. Upload the `.bin` with the same version number. For an encrypted model, [encrypt it first](#encrypt-each-build-before-uploading) and upload only the `_secure.bin` file.

Use plain versions such as `1.4.0`. Uploads accept suffixes like `1.4.0-beta`, but devices ignore the suffix, so a device on `1.4.0-beta` will not update to `1.4.0`.

## Library settings

### Prepare for an update

The device restarts by itself after installing an update. To save data or switch off a motor first, pass a function to `diy_ota_periodic_check()` instead of `NULL`. It runs just before the download:

```c
static esp_err_t before_update(void)
{
    if (motor_is_running()) {
        return ESP_FAIL;   // Skip this time and try again at the next check.
    }
    save_settings();
    return ESP_OK;         // Go ahead.
}

diy_ota_periodic_check(6 * 3600, before_update);
```

If the download or installation then fails, the device does not restart. It keeps running the current version and tries again at the next check. To undo what `before_update` did, such as switching the motor back on, set `.update_failed_cb` in your config to a function like this:

```c
static void update_failed(esp_err_t err)
{
    motor_start();
}
```

To restart at a time you choose, set `.update_done_cb`. Your code must then call `esp_restart()` itself. The library makes no more checks until it does.

The Arduino `DIYOTA` class doesn't have these options. If you need them, add `#include <diy_ota.h>` to your sketch and use the `diy_ota_…` functions instead of the class.

These functions run in the library's own task during scheduled checks, not in `loop()` or `app_main()`. Protect any data they share with the rest of your code. Keep `before_update` short, because the download must start within 15 minutes.

### Retry a version that was undone

If a new version fails its trial and the device goes back to the previous one, the library waits a day before it installs the same version again. A newer version is installed at the next check, without waiting. To change the wait, set the number of seconds before setup:

```c
// ESP-IDF, in your config
.rollback_retry_sec = 6 * 3600,
```

```cpp
// Arduino, before ota.setup()
ota.setRollbackRetry(6 * 3600);
```

Use `1` to try again at every check. The wait is counted from the last start, so a device that restarts or wakes from deep sleep more often than this skips the version until you upload a newer one.

### Check when you choose

Call `diy_ota_check(NULL)`, for example when a button is pressed. It waits until the check, and any update, has finished. If a scheduled check is already running, it returns `ESP_ERR_NOT_FINISHED` at once (`ota.check()` returns `false`). Call `diy_ota_stop_periodic_check()` to stop scheduled checks.

In ESP-IDF, call it from a task with a stack of at least 8192 bytes. The default stack of `app_main()` is too small for a download.

### Options in menuconfig

The Arduino IDE has no menuconfig, so sketches built there use the defaults below. These are in `idf.py menuconfig`, under **DIY-OTA**:

| Option | Default | What it sets |
|---|---|---|
| `DIY_OTA_SERVER_URL` | `https://piruka.ddns.net:9443` | The update server |
| `DIY_OTA_INITIAL_DELAY_SEC` | 60 | Seconds before the first scheduled check |
| `DIY_OTA_HTTP_TIMEOUT_MS` | 10000 | Network timeout. Raise it for weak Wi-Fi. |
| `DIY_OTA_ROLLBACK_RETRY_SEC` | 86400 | Seconds before a version that was undone is tried again, if your code doesn't set it |
| `DIY_OTA_TASK_STACK_SIZE` | 8192 | Stack for the checking task, in bytes |
| `DIY_OTA_TASK_PRIORITY` | 5 | FreeRTOS priority of the checking task |

### Move from 0.0.2 to 0.0.3

The default server changed from port 8443 to port 9443, and it uses a different certificate. Before you update the library in a project that uses the default address:

1. Create the model in the current DIY Manager app, and put its device key in your firmware.
2. Remove the old server certificate: leave out `cloud_pem`, or the third argument of `ota.setup()`. If you keep it, update checks fail.
3. If your project has an `sdkconfig` file, check `CONFIG_DIY_OTA_SERVER_URL` in it. A saved old address is kept. Also check that `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE` is on, as it is by default.

Test on a device you can reach over USB before you release the update.

### Use your own server certificate

If you run your own server with a certificate that is not from a public authority, pass it as `cloud_pem`, or as the third argument of `ota.setup()` in the Arduino IDE. The device then trusts only that certificate.

## Encrypt your firmware

This needs a project built with ESP-IDF. It isn't supported in the Arduino IDE.

Uploads and downloads already travel over HTTPS. Encryption also stops anyone who obtains the uploaded file, including the server, from reading it. You encrypt each build on your computer, and the device decrypts it as it installs.

Encryption hides your firmware, but it doesn't prove who made it: anyone with the public key can encrypt a file. To accept only updates you made, also look at ESP-IDF's signed app images.

Do these steps in order. You need the key pair before you create the model, and the private key before you build.

### Create a key pair

First add the lines `ota_rsa_private.pem` and `build/` to your `.gitignore`. Then run these from your project folder, **once only**. Running the first command again replaces the key without asking.

```bash
openssl genrsa -out main/ota_rsa_private.pem 3072
```

```bash
openssl rsa -in main/ota_rsa_private.pem -pubout -out ota_rsa_public.pem
```

> **Back up the private key and keep it secret.** Devices can only install updates encrypted for the key they already contain. If you lose it, you must update them over USB.
>
> Your normal build in `build/` contains this key too, as readable text. Never upload or share `ota_rsa_private.pem`, or the unencrypted `.bin` or `.elf` of this product. If you make a separate model for testing, turn encryption on for that one as well.

### Create an encrypted model

Send `ota_rsa_public.pem` to your iPhone, for example with AirDrop, and save it in Files. Add a new model with **Encrypted firmware** on, and import that file. Use the new model's name and device key in your firmware.

### Add the private key to your firmware

Add `ota_rsa_private.pem` to `EMBED_TXTFILES`, and add this to `sdkconfig.defaults`:

```ini
CONFIG_ESP_HTTPS_OTA_DECRYPT_CB=y
```

If your project already has an `sdkconfig` file, turn the option on in `idf.py menuconfig` too, because the defaults don't replace its values.

Declare the key next to the device key:

```c
extern const char rsa_private[] asm("_binary_ota_rsa_private_pem_start");
```

Then set one more field in your config, `.secret_pem = rsa_private` in ESP-IDF or `config.secret_pem = rsa_private;` in Arduino.

Anyone holding the device can read this key from its flash unless you turn on ESP-IDF flash encryption. Flash encryption permanently changes the chip, so read Espressif's guide and try it on a spare board first.

### Encrypt each build before uploading

Flash the first build over USB as normal, without encrypting it. For each update, run this from your project folder in an ESP-IDF terminal:

```bash
python managed_components/espressif__esp_encrypted_img/tools/esp_enc_img_gen.py encrypt build/my_device.bin ota_rsa_public.pem my_device_1.0.1_secure.bin
```

Uploads can't be replaced, so check the file first. Decrypt it with the key your devices have, and compare it with your build. On macOS or Linux, this should print `MATCH`:

```bash
python managed_components/espressif__esp_encrypted_img/tools/esp_enc_img_gen.py decrypt my_device_1.0.1_secure.bin main/ota_rsa_private.pem build/check.bin && cmp build/my_device.bin build/check.bin && echo MATCH
```

On Windows, run the same `decrypt` command up to `build/check.bin`. Then run `fc.exe /b build\my_device.bin build\check.bin`, which should find no differences.

Upload the `_secure.bin` file. The app should show its type as **Encrypted image**. It can't read the version inside an encrypted file, so type exactly the version you built.

## Recover from a bad update

With `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` on, or `verifyRollbackLater()` in an Arduino IDE sketch, a new version is on trial until `diy_ota_setup()` confirms it. If it crashes or restarts before then, the device returns to the previous version.

**Connect to Wi-Fi before you call `diy_ota_setup()`**, as the examples do. If you confirm an update first and it then can't join Wi-Fi, the device can only be fixed over USB. An update that starts while your Wi-Fi is down is also undone, and is [tried again a day later](#retry-a-version-that-was-undone).

Give your own Wi-Fi code a time limit. The ESP-IDF helper `example_connect()` used in this guide may wait forever if the network gives the device no address, so replace it before you ship a product.

By default, reaching `diy_ota_setup()` is enough to pass. To test more, define this function in your project and return `false` to go back. In an Arduino `.ino` or `.cpp` file, put `extern "C"` in front of it.

```c
bool diy_ota_diagnose(void)
{
    return my_sensor_is_working();
}
```

It runs inside `diy_ota_setup()`, so anything it tests must already be started.

After going back, the device [waits a day](#retry-a-version-that-was-undone) before it tries the same version again. To stop that, fix the problem and upload a **higher** version. Devices never install a lower one, so to return to old code, rebuild it with a new, higher number.

## Keys and certificates

| Item | Where it belongs | If it is lost or changed |
|---|---|---|
| Device key | In your firmware. Keep it secret. | Generate a new one in the app. The old key stops working at once. |
| RSA public key | In the app and on your computer | Create it again from the private key. |
| RSA private key | In your firmware, with a secure backup | Devices need a USB update to use a new key pair. |
| Server certificate | Only in your firmware if you [use your own](#use-your-own-server-certificate). It is not secret. | Devices need the new certificate before the server starts using it. |

> **"Regenerate device key" cuts off every device already in use.** They can't receive the new key over the air, because they need a working key to download anything. Only do this if the key has leaked and you can reach the devices over USB.

## Limits

| Limit | Value |
|---|---|
| File size | 20 MB, and it must also fit in your device's OTA slot |
| Version | `MAJOR.MINOR.PATCH`, up to 31 characters, used once per model |
| Requests | 60 per minute for each model, shared by all of its devices |
| Download link | The device must start the download within 15 minutes |

A check uses one request, and an update uses two. If many devices check at the same moment, such as after a power cut, some are refused and try again at their next check. For larger fleets, check every few hours and vary the interval between devices:

```c
#include "esp_random.h"

diy_ota_periodic_check(6 * 3600 + esp_random() % 3600, NULL);
```

## Troubleshooting

### In the app

| Message | What to do |
|---|---|
| a model with this name already exists | You or another user has that name. Choose a different one. |
| this version already exists | Raise `PROJECT_VER`, or `FW_VERSION` in the Arduino IDE, then rebuild and upload again. |
| This file is not an ESP firmware image | Choose the app file from [step 5](#5-upload-an-update), not an `.elf` or `.zip`. |
| … expects encrypted firmware | [Encrypt the build](#encrypt-your-firmware) first, or use a model without encryption. |
| The file is not a PEM public key | You probably chose the private key. Import `ota_rsa_public.pem`. |

### When you build

| Problem | What to do |
|---|---|
| `CONFIG_DIY_OTA_…` undeclared in the Arduino IDE | You have an older copy of the library. [Install it again](#in-the-arduino-ide). |
| Undefined reference to `DIYOTA::…` in an ESP-IDF build | Use the `diy_ota_…` functions instead of the `DIYOTA` class. |
| The app is too big for its partition | Make both OTA slots larger, or make the app smaller. |

### In the device log

| Log message | What to do |
|---|---|
| Version check failed | The device can't reach or trust the server. Check Wi-Fi. If you came from 0.0.2, [remove the old certificate](#move-from-002-to-003). |
| Without cloud_pem, CONFIG_MBEDTLS_CERTIFICATE_BUNDLE=y is needed | Turn that option on and flash over USB. |
| Download URL request failed | The connection dropped, or the server refused. The device tries again at its next check. |
| Version check: HTTP 404 | The address is not a DIY Manager server. Check `DIY_OTA_SERVER_URL`. |
| Version check: HTTP 401 | The device key is wrong or was replaced. Check that the file has no extra spaces or line break. |
| Version check: HTTP 403 | The key belongs to a different model. Check `model_name`. |
| Version check: HTTP 429 | Too many requests for this model. The device tries again at its next check. |
| The server has no model named … | The model name in your code is misspelled. Capital letters matter. |
| No firmware published for … | Nothing has been uploaded to this model yet. |
| Downloaded image version … is not newer | The version you typed in the app doesn't match the one in the file. Raise both and upload again. In the Arduino IDE, also check that `app_version.c` is in your sketch folder. |
| Version … was rolled back | That version failed its trial on this device. Upload a fixed, higher version, or wait for the next try. |
| secret_pem needs CONFIG_ESP_HTTPS_OTA_DECRYPT_CB=y | Turn that option on and flash over USB. |
| secret_pem is not a valid RSA-3072 private key | The embedded file is damaged, or is not the private key. Embed `ota_rsa_private.pem` with `EMBED_TXTFILES`. If the file is right, the app may have too little free memory. |
| The file is not an app image, or Cannot read the new app | The uploaded file is not a normal build. If it is encrypted, set `.secret_pem`. |
| Magic Verification failed | This device expects an encrypted file, but the uploaded one isn't encrypted. |
| mbedtls_pk_decrypt returned … | The file was encrypted with a public key that doesn't match this device's private key. |
| Cannot start decryption: out of memory | The app has too little free memory for the update. |
| esp_https_ota_begin failed, or Download failed | Check that the app fits in the OTA slot and that Wi-Fi is stable. For encrypted models, check that you encrypted with the matching public key. |

### Test the key from your computer

On macOS or Linux, this makes the same request as your device and shows the server's full answer:

```bash
curl -H "Authorization: Bearer $(cat main/device_key.txt)" "https://piruka.ddns.net:9443/api/v2/firmware?model=MyDevice"
```

## License

See [LICENSE](LICENSE).
