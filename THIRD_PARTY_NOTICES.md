# Dependencias y material de terceros

El código propio de Kid Voices no recibe una licencia pública adicional por
la creación de este repositorio privado.

## Muestra de voz de referencia

`main/assets/voice_sample.wav` deriva de
`examples/peripherals/dac/dac_continuous/dac_audio/tools/hi_idf_audio.wav` del
[ESP-IDF de Espressif](https://github.com/espressif/esp-idf/tree/0e6b480f858c69862ffb6001d96e9eef74599a6e/examples/peripherals/dac/dac_continuous/dac_audio),
commit `0e6b480f858c69862ffb6001d96e9eef74599a6e`, bajo la licencia Apache2.0 del SDK.
No es una grabación privada de un usuario. Solo se reutiliza el asset, no el
controlador DAC de ese ejemplo (incompatible con esta placa).

La transformación propia está en `tools/prepare_voice.py`: resta DC, filtra,
reduce48k→16k y normaliza el pico a16384. Origen y derivado tienen sus hashes en
`main/assets/README.md`. Se conserva el texto de licencia del SDK en
[`docs/licenses/ESP-IDF-Apache-2.0.txt`](docs/licenses/ESP-IDF-Apache-2.0.txt).

## Componentes y servicios

El BSP, esp_codec_dev, LittleFS, button y demás componentes se descargan mediante
su manifiesto/lock y conservan sus licencias originales; sus fuentes generadas
o descargadas no se copian a Git. Las dependencias Python/Node y el binario FFmpeg
se obtienen mediante los locks de `integrations/`; consultar sus licencias al
redistribuir software o binarios. OpenWA es un proyecto independiente, no afiliado
con WhatsApp/Meta. No se incluyen credenciales ni sesiones de autenticación.
