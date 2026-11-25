> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

ESTADO: archivo historico de pruebas. El firmware actual es AUDIO SOLUTION V1; ver README.md y AUDIO.md. No usar estos controles antiguos para la version actual.

# Kid Voices: buttons (phase 1)

Phase 1 introduced button input. Phase 2 also initializes speaker playback;
see `VOLUME_TEST.md` for the current MODE/VOL+/-/SET amplitude-test controls.
The official BSP supplies the shared ADC mapping
and thresholds; no application GPIO mapping is used. Kid Voices translates the
BSP identifiers to the physical labels of the tested board as described below.

## Physical button mapping (ESP32-S31-Korvo-1 V1.1)

The user's physical test with BSP `espressif/esp32_s31_korvo_1` 1.1.0 found:

| Physical button | BSP handle index | BSP ADC min/max (unchanged) | Published ID / log name |
| --- | --- | --- | --- |
| SET | `BSP_BUTTON_VOLP` | 1600 / 1800 | `KV_BUTTON_SET` / SET |
| MODE | `BSP_BUTTON_VOLM` | 1118 / 1318 | `KV_BUTTON_MODE` / MODE |
| VOL- | `BSP_BUTTON_MODE` | 643 / 843 | `KV_BUTTON_VOLM` / VOLM |
| VOL+ | `BSP_BUTTON_SET` | 244 / 444 | `KV_BUTTON_VOLP` / VOLP |

Inspection of the installed BSP's header and `src/bsp_button.c` confirms that
`bsp_iot_button_create()` stores the handles in enum order: SET, MODE, VOLP,
VOLM. The original application indexed those handles correctly and its name
functions matched its enum values. The discrepancy is between the BSP's named
ADC identifiers and the physical labels observed on this board, not the
PRESSED/RELEASED/LONG_PRESSED event names or an accidental handle permutation.

The explicit `s_bindings` table in `main/kv_buttons.c` now translates the BSP
handle index into the physical Kid Voices ID for all three event types. No
BSP source or ADC threshold has been changed. This mapping is based on the
reported physical test; the corrected firmware still needs a board retest.

`main/kv_buttons.c` owns a 32-entry FreeRTOS queue. The button timer task callbacks
send with zero timeout; if the consumer cannot keep up, new events are dropped.
`app_main` consumes the queue and logs events. Initialize the module once; an
initialization failure is logged and stops application startup (no retry).

Verified against the downloaded `espressif/button` 4.2.3:

```c
typedef void (*button_cb_t)(void *button_handle, void *usr_data);
esp_err_t iot_button_register_cb(button_handle_t btn_handle,
    button_event_t event, button_event_args_t *event_args,
    button_cb_t cb, void *usr_data);
button_event_t iot_button_get_event(button_handle_t btn_handle);
```

The registered events are `BUTTON_PRESS_DOWN`, `BUTTON_PRESS_UP`, and
`BUTTON_LONG_PRESS_START`. NULL event arguments select the configured default
long press threshold (1500 ms). Callbacks run in `ESP_TIMER_TASK` context.
Sources: `managed_components/espressif__button/include/iot_button.h`,
`iot_button.c`, `Kconfig`, and the BSP's `src/bsp_button.c`.

## Build and test

In a Windows command prompt, with Python available on PATH:

```bat
call C:\Espressif\esp-idf-s31\export.bat
cd /d C:\Kid_Voices\firmware
idf.py --version
idf.py build
```

Only when ready to write the board:

```bat
idf.py -p COM6 flash monitor
```

For each button individually, verify:

1. A short press logs `PRESSED`, then `RELEASED` with the correct button name.
2. Hold for about two seconds: `PRESSED`, one `LONG_PRESSED`, then `RELEASED`.
3. Repeat short and long presses on all four buttons.
4. Leave running at least 30 seconds: no periodic application reboot.

Example: `kid_voices: SET LONG_PRESSED tick=...`.
Exit the monitor with Ctrl+]. Simultaneous button combinations are not part of
this test because the BSP uses a shared ADC resistor ladder.

