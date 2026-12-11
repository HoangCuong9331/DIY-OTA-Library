cmake_minimum_required(VERSION 3.16)

# diy_ota is pulled in via main/idf_component.yml (path dependency on ../..).
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(diy_ota_on_esp_idf)
