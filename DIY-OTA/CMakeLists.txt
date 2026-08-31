# DIY-OTA esp-idf component.
#
# Note: this component only builds the pure-C esp-idf interface
# (diy_ota.h / diy_ota.c). The Arduino-C++ wrapper (DIY-OTA.h / DIY-OTA.cpp)
# is picked up separately by the Arduino build system (arduino-esp32),
# which compiles every .cpp under src/ automatically.
idf_component_register(
    SRCS "src/diy_ota.c"
    INCLUDE_DIRS "src"
    REQUIRES esp_common log
)
