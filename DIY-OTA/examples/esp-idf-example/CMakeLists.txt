cmake_minimum_required(VERSION 3.16)

# The app's version. Raise it for every update.
set(PROJECT_VER "1.0.0")

# diy_ota is pulled in via main/idf_component.yml (path dependency).
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(diy_ota_on_esp_idf)
