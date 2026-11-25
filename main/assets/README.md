# Muestra de voz incorporada

`voice_sample.wav` deriva del asset local de ESP-IDF:
`examples/peripherals/dac/dac_continuous/dac_audio/tools/hi_idf_audio.wav`.
Se reutiliza únicamente el audio; el controlador DAC de ese ejemplo no es
compatible con ESP32-S31 y no se incorpora.

Preparación reproducible con `firmware/tools/prepare_voice.py`: elimina DC,
filtra antes de reducir 48 kHz a 16 kHz y normaliza a pico 16384 (-6,02 dBFS).
Salida: PCM16 mono, 31.942 muestras, aproximadamente 1,996 s.
La frase es la muestra del SDK, no una grabación de los micrófonos de la placa.

SHA256 de origen: `6d384021cab0b8b102b7178a86ad61aa0dd69dff4886dd67852f9b4fb428d325`.
SHA256 derivado: `8f3cf570a72d85d5e163dd275c00002d57d0146776f508588526a0e2542bd9e1`.
