# Hardware y BSP

Objetivo comprobado: ESP32-S31-Korvo-1 V1.1, ES8389, NS4150B y J15 derecho.
MIC1/U6 corresponde a ADC1 y RX slot0 en la captura validada. El formato activo
es TDM Philips4×16 a16kHz, BCLK esperado1.024MHz. No se copian supuestos del
diagnóstico STD al código activo.

Los pines y botones proceden del BSP1.1.0 fijado en el manifiesto/lock. Los cuatro
botones comparten ADC y conservan la correspondencia física corregida. Ver
`BUTTONS.md` y `../architecture/README.md`. Los registros, ganancia y configuración
de amplificador están preservados en `main/kv_audio.c`; esta importación no los cambia.

Referencia oficial de placa:
https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s31/esp32-s31-korvo-1/user_guide.html
