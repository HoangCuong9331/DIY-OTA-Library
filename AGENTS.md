# DIY-OTA guide for coding agents

Use this file to add DIY-OTA updates to a user's ESP32 firmware project. [README.md](https://raw.githubusercontent.com/HoangCuong9331/DIY-OTA-Library/main/README.md) is the full guide for people and holds the complete example files. Read its section 3, then 4a (ESP-IDF) or 4b (Arduino), before you edit anything.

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
2. **`main/device_key.txt`**, one line starting with `ouk_v1_`, with no line break at the end.
3. **`main/server_cert.pem`**, the DIY Manager server certificate. The user gets it from **Profile → Join the Chat** in the app.
4. **Encrypted model or not.** Assume not, unless the user says so.
5. **Devices already in use.** If there are any, a changed partition table or bootloader setting can't reach them by OTA. Tell the user before you change either.

If a key or certificate is missing, finish the other work and say what is missing. Don't invent a placeholder certificate or turn off TLS checks.

## Rules

- Don't print, log or commit `device_key.txt` or `ota_rsa_private.pem`. Check that both are in `.gitignore`. Check a key file's format without showing its contents.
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
| Only a `.ino` file, or `platformio.ini` with `framework = arduino` | Not supported as it is. Explain that it must be built with ESP-IDF, and ask before converting the project to README 4b. |

ESP-IDF must be 5.1 or a later 5.x release. Check with `idf.py --version`.

## Changes to make

1. **Top-level `CMakeLists.txt`**: `set(PROJECT_VER "1.0.0")` before `project()`. If the project already has a version, keep it, in the form `MAJOR.MINOR.PATCH` with no `v`. `CONFIG_APP_PROJECT_VER_FROM_CONFIG` must be off, because it overrides `PROJECT_VER`.
2. **Partition table**: an `otadata` partition and two app slots, `ota_0` and `ota_1`, of equal size. Each must be larger than the built app, with room to grow. App slot offsets must be multiples of `0x10000`.
3. **`sdkconfig.defaults`**: the README options for the project type. If `sdkconfig` already exists, these defaults don't replace its values, so change them there too.
4. **`main/idf_component.yml`**: the `diy_ota` git dependency, with `path: DIY-OTA` and `version: "0.0.2"`.
5. **`main/CMakeLists.txt`**: add `server_cert.pem` and `device_key.txt` to `EMBED_TXTFILES`.
6. **Application code**: call `diy_ota_setup()` once on every boot, before anything likely to fail or restart. Call `diy_ota_periodic_check()` after the network is started.
7. **Arduino only**: define `extern "C" bool verifyRollbackLater() { return true; }`.

For an encrypted model, also embed `ota_rsa_private.pem`, set `.secret_pem`, and set `CONFIG_ESP_HTTPS_OTA_DECRYPT_CB=y`.

## API

```c
typedef struct {
    const char *server_url;   // NULL uses CONFIG_DIY_OTA_SERVER_URL
    const char *api_key;      // required: device key
    const char *model_name;   // required
    const char *cloud_pem;    // required: server certificate
    const char *secret_pem;   // NULL for plain firmware
    void (*update_done_cb)(void); // NULL restarts the device after an update
} ota_setup_config_t;

esp_err_t diy_ota_setup(const ota_setup_config_t *config);
esp_err_t diy_ota_periodic_check(uint32_t interval_sec, esp_err_t (*before_update)(void));
esp_err_t diy_ota_check(esp_err_t (*before_update)(void));
esp_err_t diy_ota_stop_periodic_check(void);
bool diy_ota_diagnose(void);  // optional: define it to test a new version
```

Things that are easy to get wrong:

- `diy_ota_setup()` copies its strings. A second call returns `ESP_ERR_INVALID_STATE`.
- `diy_ota_check()` blocks for the whole download and needs a large stack. The library's own task uses 8192 bytes.
- `before_update` skips the update for now if it returns anything except `ESP_OK`.
- `diy_ota_diagnose()` runs inside `diy_ota_setup()`. Returning `false` restores the previous version and restarts.
- If you set `update_done_cb`, your code must restart the device.
- In C++, `diy_ota_diagnose()` needs `extern "C"`. The `DIYOTA` class is not compiled in an ESP-IDF build.

## Version rules

- The version entered in the app must equal `PROJECT_VER` in the uploaded file. If not, the device downloads it, rejects it, and tries again at every check.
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
curl -sS -w '\nHTTP %{http_code}\n' --cacert main/server_cert.pem -H "Authorization: Bearer $(cat main/device_key.txt)" "https://piruka.ddns.net:8443/api/v2/firmware?model=MODEL_NAME"
```

| Result | Meaning |
|---|---|
| 200 | Working. The answer has the newest `version`. |
| 404 `no firmware for model` | Working. Nothing has been uploaded yet. |
| 404 `model not found` | The model name is wrong. |
| 401 | The key is wrong, badly formatted or revoked. |
| 403 | The key belongs to another model. |
| 429 | More than 60 requests in a minute for this model. Wait before trying again. |
| Certificate error | Wrong `server_cert.pem`. Don't bypass it with `-k`. |

With the user's agreement, flash with `idf.py flash`. In the serial log, `diy_ota: No firmware published for <model> yet` or `diy_ota: Running X, server has Y` means the device can reach the server. The first message also appears when the model name is wrong, so compare it with the app. `idf.py monitor` needs an interactive terminal, so you may have to ask the user to run it and send you the log.

For any other message, use the troubleshooting tables in the README.

## Prepare a release

1. Raise `PROJECT_VER` and run `idf.py build`.
2. For an encrypted model, encrypt the file:

   ```bash
   python managed_components/espressif__esp_encrypted_img/tools/esp_enc_img_gen.py encrypt build/PROJECT.bin ota_rsa_public.pem PROJECT_VERSION_secure.bin
   ```

3. Tell the user the full path of the file to upload, the exact version to enter, and the model to choose. Use the app file, `build/<project>.bin`, never `bootloader.bin` or a merged image.
4. Remind them that the upload is live immediately for every device of that model.

## Done when

- `idf.py build` succeeds and the app fits its OTA slot.
- `project_version` is a plain `MAJOR.MINOR.PATCH` version.
- Rollback is on, and `diy_ota_setup()` runs on every boot.
- Keys are ignored by git.
- You have told the user what you changed, what you tested and what you didn't, and their next step in the app.

Don't say that OTA works until a device has installed an update. Until then, say that it builds and has not been tested on a device.
