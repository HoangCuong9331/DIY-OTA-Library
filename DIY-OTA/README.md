# DIY-OTA

An OTA-update client library targeting ESP32, implemented on top of **esp-idf**
and exposed through two interfaces:

- **esp-idf (C)** — `diy_ota_setup`, `diy_ota_periodic_check`, `diy_ota_check`
- **Arduino (C++)** — the `DIYOTA` class: `setup`, `periodicCheck`, `check`

This repo currently only defines the **interface** (headers + thin/stub
implementations). Fill in the real networking/OTA logic in `src/diy_ota.c`.

## Layout

```
DIY-OTA/
├── CMakeLists.txt          esp-idf component build file
├── idf_component.yml       esp-idf component manifest
├── library.properties      Arduino library manifest (legacy format)
├── library.json            Arduino/PlatformIO library manifest
├── src/
│   ├── diy_ota.h           esp-idf C interface
│   ├── diy_ota.c           esp-idf C implementation (stub)
│   ├── DIY-OTA.h           Arduino C++ interface
│   └── DIY-OTA.cpp         Arduino C++ implementation (stub, wraps diy_ota.*)
└── examples/
    ├── ArduinoExample/ArduinoExample.ino
    └── esp-idf-example/main/main.c
```

## esp-idf usage

```c
#include "diy_ota.h"

diy_ota_setup(api_key, model_name, cloud_pem, secret_pem, my_diagnose_cb);
diy_ota_periodic_check(3600, my_update_prepare_cb);
// or: diy_ota_check(my_update_prepare_cb);
```

Add as a component (e.g. via `idf_component.yml` dependency or by placing
this folder under your project's `components/`).

## Arduino usage

```cpp
#include <DIY-OTA.h>

DIYOTA ota;

void setup() {
  ota.setup(apiKey, modelName, serverPem, myDiagnoseCallback); // callback optional
  ota.periodicCheck(3600);
}
```

Install by placing this folder under `Arduino/libraries/`, or referencing it
as a PlatformIO `lib_deps` entry.

## API notes

- `diagnoseCallback` / `diagnose_cb` is **optional**, takes no arguments, and
  returns a `bool`: `true` to allow the OTA flow to proceed, `false` to
  block it.
- `updatePrepareCallback` (esp-idf only) is **optional**, takes no arguments,
  and returns `esp_err_t`: return `ESP_OK` to allow an already-downloaded
  update to be applied, or any other error code to abort it. It's invoked
  right before the update is applied so the app can prepare for a restart.
- The Arduino interface intentionally hides `secretPem` / the
  update-prepare hook to keep the sketch-facing API minimal; extend
  `DIYOTA` if your project needs them exposed.
