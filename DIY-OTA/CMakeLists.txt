# DIY-OTA esp-idf component.
#
# Note: this component only builds the pure-C esp-idf interface
# (diy_ota.h / diy_ota.c). The Arduino-C++ wrapper (DIY-OTA.h / DIY-OTA.cpp)
# is picked up separately by the Arduino build system (arduino-esp32),
# which compiles every .cpp under src/ automatically.
#
# A component's CMakeLists must not call project(); build it through an
# application such as examples/esp-idf-example.
#
# espressif/esp_encrypted_img comes from idf_component.yml and is added to the
# requirements by the component manager.

idf_component_register(
    SRCS "src/diy_ota.c"
    INCLUDE_DIRS "src"
    REQUIRES esp_http_client esp_https_ota app_update esp_app_format bootloader_support json log esp_system mbedtls
)
