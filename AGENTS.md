# DIY-OTA guide for coding agents

Use this file to add DIY-OTA updates to a user's ESP32 firmware project. [README.md](https://raw.githubusercontent.com/HoangCuong9331/DIY-OTA-Library/main/README.md) is the full guide for people and holds the complete example files. Read its section 3, then 4a (ESP-IDF) or 4b (Arduino), before you edit anything. For an Arduino IDE sketch, read only 4b.

If you are changing this library itself, the C API is in `DIY-OTA/src/diy_ota.h` and `diy_ota.c`.

## Goal

The user's firmware checks the DIY Manager server on a schedule and installs newer versions by itself. The work is done when every item under [Done when](#done-when) is true.

## Who does what

The user does these in the DIY Manager iPhone app. You can't do them, and there is no supported command-line alternative:

- Create the model and copy its device key, which is shown once
- Import an RSA public key for an encrypted model
- Upload each `.bin`

You do the code, configuration and builds, and tell the user exactly which file to upload and which version to enter.

## Before you edit

Look in the project first, and ask the user only for what you can't find:

1. **Model name.** It must match the app exactly, including capitals.
2. **The device key**, starting with `ouk_v1_`. ESP-IDF projects keep it in `main/device_key.txt`, on one line with no line break at the end. Arduino IDE sketches keep it in `secrets.h` and don't use that file.
3. **Encrypted model or not.** Assume not, unless the user says so. If it is, also read "Encrypt your firmware" in the README before you edit: it has the key commands and the order of the steps.
4. **Devices already in use.** If there are any, a changed partition table or bootloader setting can't reach them by OTA. Tell the user before you change either.
5. **Library 0.0.2 or earlier already in use.** Version 0.0.3 moved to a new server with a different certificate. Follow "Move from 0.0.2 to 0.0.3" in the README.

No server certificate file is needed: leave `cloud_pem` as `NULL` to use the built-in CA bundle. If a key is missing, finish the other work and say what is missing. Don't turn off TLS checks.

## Rules

- Don't print, log or commit `device_key.txt` or `ota_rsa_private.pem`. Check that both are in `.gitignore`, and `build/` too, because the built files contain the keys. Check a key file's format without showing its contents.
- Ask before you flash or erase a board. Erasing flash also removes saved settings.
- Never enable flash encryption or secure boot, or run `espefuse.py`, unless the user explicitly asks. These permanently change the chip.
- Never advise **Regenerate device key** as a routine fix. It cuts off every device already in use until each is reflashed over USB.
- Never replace an existing RSA key pair. Devices in use can only decrypt updates made for the key they contain.
- Keep the user's existing Wi-Fi code, partitions and settings unless they stop OTA from working.

## Choose the project type

| What you find | What to do |
|---|---|
| `CMakeLists.txt` containing `project.cmake` | ESP-IDF. Follow README 4a. |
| The same, plus an `arduino-esp32` dependency | Arduino as an ESP-IDF component. Follow README 4b. |
| A `.ino` file and no `CMakeLists.txt` | Arduino IDE sketch. Follow [Arduino IDE sketches](#arduino-ide-sketches). |
| `platformio.ini` with `framework = arduino` | Not tested. Tell the user, and ask before you try it. |

For the first two, ESP-IDF must be 5.1 or a later 5.x release. Check with `idf.py --version`.

## Arduino IDE sketches

These replace the ESP-IDF steps in the rest of this guide. The rules, API and version rules still apply.

An update has been tested on an ESP32-C3 with Espressif's esp32 core 3.3.11. Encrypted firmware is not supported here; for that, ask before converting the project to an ESP-IDF build.

1. **Library**: the `DIY-OTA` folder must be in the sketchbook's `libraries` folder, or pass its path to `arduino-cli compile` with `--library`.
2. **Files**: copy `app_version.c`, `version.h` and `secrets.h` from `DIY-OTA/examples/ArduinoExample` into the sketch folder. Don't edit `app_version.c`. Without it, the device rejects every update.
3. **Secrets**: add `secrets.h` to `.gitignore`, and ask the user to fill in the key and Wi-Fi details themselves. Don't print the file once it is filled in.
4. **Code**: follow `ArduinoExample.ino`. Keep `verifyRollbackLater()`, and `SET_LOOP_TASK_STACK_SIZE` if the sketch calls `ota.check()`. The sketch can use the `DIYOTA` class or the C API.
5. **Partition scheme**: one with two OTA slots, such as `min_spiffs` on a 4 MB board. If devices are already in use, a changed scheme can't reach them by OTA.
6. **Build**: use the Arduino IDE, or `arduino-cli` with the board's own FQBN. For an ESP32-C3:

   ```bash
   arduino-cli compile --fqbn esp32:esp32:esp32c3:CDCOnBoot=cdc,PartitionScheme=min_spiffs --export-binaries .
   ```

   Check the version inside the file. This prints it, and it must equal `FW_VERSION`:

   ```bash
   xxd -s 48 -l 32 path/to/SKETCH.ino.bin
   ```

7. **Release**: raise `FW_VERSION` in `version.h`, build, and give the user the file ending in `.ino.bin`. Don't use the bootloader, partitions or merged file.

Only the library's `diy_ota:` error messages appear in the serial output, so print the version and results from the sketch. `ota.check()` returns `true`, and `diy_ota_check()` returns `ESP_OK`, when the server has no firmware for the model yet.

## Changes to make

For projects built with ESP-IDF:

1. **Top-level `CMakeLists.txt`**: `set(PROJECT_VER "1.0.0")` before `project()`. If the project already has a version, keep it, in the form `MAJOR.MINOR.PATCH` with no `v`. `CONFIG_APP_PROJECT_VER_FROM_CONFIG` must be off, because it overrides `PROJECT_VER`.
2. **Partition table**: an `otadata` partition and two app slots, `ota_0` and `ota_1`, of equal size. Each must be larger than the built app, with room to grow. App slot offsets must be multiples of `0x10000`.
3. **`sdkconfig.defaults`**: the README options for the project type. If `sdkconfig` already exists, these defaults don't replace its values, so change them there too.
4. **`main/idf_component.yml`**: the `diy_ota` git dependency, with `path: DIY-OTA` and `version: "0.0.4"`. For a local copy, use only `path`, relative to this file, and name the entry exactly like the folder: `DIY-OTA:`, not `diy_ota:`. Otherwise the build stops with `Failed to resolve component 'diy_ota'`. Leave `REQUIRES` out of `main/CMakeLists.txt`, so that `main` finds the library by itself.
5. **`main/CMakeLists.txt`**: add `device_key.txt` to `EMBED_TXTFILES`.
6. **Application code**: call `diy_ota_setup()` once on every boot, after trying Wi-Fi with a time limit. It confirms a new update, so an update confirmed before Wi-Fi works can only be fixed over USB. If your code carries on without Wi-Fi, make `diy_ota_diagnose()` return `false` when it isn't connected. Call `diy_ota_periodic_check()` last.
7. **Arduino code only**: define `extern "C" bool verifyRollbackLater() { return true; }`.

For an encrypted model, also embed `main/ota_rsa_private.pem`, set `.secret_pem`, and set `CONFIG_ESP_HTTPS_OTA_DECRYPT_CB=y`. The build fails until the user has created the key pair. Put `ota_rsa_private.pem` in `.gitignore` without a folder, so that it covers every copy. Never run `openssl genrsa` if the file already exists, because that replaces the key without asking.

## API

```c
typedef struct {
    const char *server_url;   // NULL uses CONFIG_DIY_OTA_SERVER_URL
    const char *api_key;      // required: device key
    const char *model_name;   // required
    const char *cloud_pem;    // server certificate; NULL uses the ESP-IDF CA bundle (0.0.3 or later)
    const char *secret_pem;   // NULL for plain firmware
    void (*update_done_cb)(void); // NULL restarts the device after an update
    void (*update_failed_cb)(esp_err_t err); // optional: undo what before_update did
    uint32_t rollback_retry_sec; // wait before retrying a rolled-back version; 0 means one day
} ota_setup_config_t;

esp_err_t diy_ota_setup(const ota_setup_config_t *config);
esp_err_t diy_ota_periodic_check(uint32_t interval_sec, esp_err_t (*before_update)(void));
esp_err_t diy_ota_check(esp_err_t (*before_update)(void));
esp_err_t diy_ota_stop_periodic_check(void);
bool diy_ota_diagnose(void);  // optional: define it to test a new version
```

Things that are easy to get wrong:

- `diy_ota_setup()` copies its strings. A second call returns `ESP_ERR_INVALID_STATE`.
- `diy_ota_check()` blocks for the whole download and needs a large stack. The library's own task uses 8192 bytes. It returns `ESP_ERR_NOT_FINISHED` if another check is running, so don't wrap it in `ESP_ERROR_CHECK`.
- Callbacks run in the task that does the check: the library's own task for scheduled checks, or the caller of `diy_ota_check()`. Protect data they share with other tasks.
- You can start and stop scheduled checks from any task, and from inside a callback.
- In an Arduino IDE sketch, `#include <diy_ota.h>` gives you these C functions.
- `before_update` skips the update for now if it returns anything except `ESP_OK`.
- `diy_ota_diagnose()` runs inside `diy_ota_setup()`. Returning `false` restores the previous version and restarts.
- A rolled-back version is skipped for `rollback_retry_sec`, counted from the last start. Checks still return `ESP_OK`. A newer version is installed without waiting. In the `DIYOTA` class, call `setRollbackRetry(seconds)` before `setup()`.
- If you set `update_done_cb`, your code must restart the device.
- In C++, `diy_ota_diagnose()` needs `extern "C"`. The `DIYOTA` class is not compiled in an ESP-IDF build.

## Version rules

- The version entered in the app must equal the version in the uploaded file (`PROJECT_VER`, or `FW_VERSION` in an Arduino IDE sketch). The device only checks that the file's version is higher than the one it runs. If you enter a higher number than the file has, the device downloads and rejects the file again at every check, calling `before_update` each time.
- Devices install only a higher version. They compare the three numbers and ignore suffixes such as `-beta`.
- An uploaded version can't be replaced or deleted. To undo a release, rebuild the old code with a higher version.

## Verify

Build, and confirm that the app fits its slot:

```bash
idf.py build
```

Read `project_version` from `build/project_description.json` and confirm it equals `PROJECT_VER`.

If you are on macOS or Linux and the user agrees to a network request, test the key without a board. This doesn't print the key:

```bash
curl -sS -w '\nHTTP %{http_code}\n' -H "Authorization: Bearer $(cat main/device_key.txt)" "https://piruka.ddns.net:9443/api/v2/firmware?model=MODEL_NAME"
```

| Result | Meaning |
|---|---|
| 200 | Working. The answer has the newest `version`. |
| 404 `no firmware for model` | Working. Nothing has been uploaded yet. |
| 404 `model not found` | The model name is wrong. |
| 401 | The key is wrong, badly formatted or revoked. |
| 403 | The key belongs to another model. |
| 429 | More than 60 requests in a minute for this model. Wait before trying again. |
| Certificate error | The server or network has a problem. Tell the user, and don't bypass it with `-k`. |

With the user's agreement, flash with `idf.py flash`. In the serial log, `diy_ota: No firmware published for <model> yet` or `diy_ota: Running X, server has Y` means the device can reach the server and its key and model name are right. `idf.py monitor` needs an interactive terminal, so you may have to ask the user to run it and send you the log.

For any other message, use the troubleshooting tables in the README.

## Prepare a release

1. Raise `PROJECT_VER` and run `idf.py build`.
2. For an encrypted model, encrypt the file and check it, in an ESP-IDF terminal. It must print `MATCH`:

   ```bash
   python managed_components/espressif__esp_encrypted_img/tools/esp_enc_img_gen.py encrypt build/PROJECT.bin ota_rsa_public.pem PROJECT_VERSION_secure.bin
   python managed_components/espressif__esp_encrypted_img/tools/esp_enc_img_gen.py decrypt PROJECT_VERSION_secure.bin main/ota_rsa_private.pem build/check.bin && cmp build/PROJECT.bin build/check.bin && echo MATCH
   ```

   Give the user only the `_secure.bin` file. The unencrypted `.bin` and `.elf` contain the private key, so they must never be uploaded or shared, not even to a test model.

3. Tell the user the full path of the file to upload, the exact version to enter, and the model to choose. For a model without encryption, use the app file, `build/<project>.bin`, never `bootloader.bin` or a merged image.
4. Remind them that the upload is live immediately for every device of that model.

## Done when

- The build succeeds and the app fits its OTA slot.
- The version is a plain `MAJOR.MINOR.PATCH` version.
- Rollback is on, and `diy_ota_setup()` runs on every boot.
- Keys are ignored by git.
- You have told the user what you changed, what you tested and what you didn't, and their next step in the app.

Don't say that OTA works until a device has installed an update. Until then, say that it builds and has not been tested on a device.
