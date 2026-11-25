# Read only the installed BSP's verified pin macros. Do not pull its STD-only
# audio initializer or display/camera dependencies into this simplex TDM test.
set(bsp_dir "${CMAKE_CURRENT_LIST_DIR}/../../../firmware/managed_components/espressif__esp32_s31_korvo_1")
file(READ "${bsp_dir}/idf_component.yml" bsp_manifest)
if(NOT bsp_manifest MATCHES "version: 1\\.1\\.0")
    message(FATAL_ERROR "Expected installed BSP 1.1.0; audit the reference before changing versions")
endif()
file(READ "${bsp_dir}/include/bsp/esp32_s31_korvo_1.h" bsp_header)
set(pin_header "#pragma once\n#include \"driver/gpio.h\"\n/* Generated verbatim from the installed BSP 1.1.0; do not edit. */\n")
foreach(pin BSP_I2C_SDA BSP_I2C_SCL BSP_I2S_MCLK BSP_I2S_SCLK BSP_I2S_LCLK BSP_I2S_DOUT BSP_POWER_AMP_IO)
    string(REGEX MATCH "#define[ \t]+${pin}[ \t]+\\(GPIO_NUM_[A-Z0-9_]+\\)" declaration "${bsp_header}")
    if(NOT declaration)
        message(FATAL_ERROR "Missing verified BSP macro ${pin}")
    endif()
    string(APPEND pin_header "${declaration}\n")
endforeach()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/board_pins.h" "${pin_header}")
idf_component_register(SRCS "reference_main.c" "kv_buttons.c"
    INCLUDE_DIRS "${CMAKE_CURRENT_BINARY_DIR}"
    PRIV_REQUIRES esp_codec_dev esp32_s31_korvo_1 button esp_driver_i2s esp_driver_i2c esp_driver_gpio freertos log)
