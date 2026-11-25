> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

# KID VOICES - OPENWA MVP

Proyecto C:\Kid_Voices\firmware, ESP-IDF6.2, esp32s31, COM6.
Audio, Wi-Fi y LittleFS validados anteriormente; **OpenWA MVP cargado y validado
físicamente de extremo a extremo el 24-11-2026**: SET → WhatsApp → voz de respuesta
→ MODE, con recepción y calidad confirmadas por el usuario. Se conserva el motor de audio/TDM/ES8389,
volumen, normalización, BSP, particiones y los tres mensajes anteriores.

- SET: grabar; soltar guarda y encola SOLO ese nuevo mensaje cuando voice enable-test está activo.
- MODE corto: último mensaje INCOMING; si no hay ninguno, informa por consola.
- MODE largo: referencia. VOL+/− y parada SET conservados.
- voice disable: suspende transferencias; no elimina archivos.

[Arranque y prueba del MVP](../../../integrations/openwa/README.md).
[Servidor](../../../integrations/server/README.md).
Respaldo verificado: C:\Kid_Voices\backups\voice_messaging_before_openwa_v1.

Build incremental PASS: build/kid_voices_openwa_mvp.bin, 1274144bytes,
factory0x200000/2MiB, libres823008bytes. SHA256:
e7f2ffb82b21cab5fe1b781a3a0ee80b687205646fa12fd442432bcad4fec5ea.
Se cargó únicamente la app en0x200000 y se verificó que NVS/PHY/LittleFS/tabla y
bootloader no cambiaron durante la carga. Los tres mensajes anteriores siguen
válidos. Ahora hay5/5 mensajes (los tres anteriores y las dos pruebas nuevas):
no se borran automáticamente. COM6 quedó libre y los servicios siguen activos.
Resultado breve: `../validation_logs/openwa_device_validation/result.json`.

```powershell
cd C:\Kid_Voices\firmware
. C:\Espressif\esp-idf-s31\export.ps1
# CARGA MANUAL, solo la app ya compilada; no erase-flash:
python -m esptool --chip esp32s31 -p COM6 -b 115200 --no-stub write-flash --flash-mode dio --flash-size 16MB --flash-freq 80m 0x200000 build\kid_voices_openwa_mvp.bin
idf.py -p COM6 -b 115200 monitor
```

Resultados: tests/build/openwa_firmware_verified.json y
../validation_logs/openwa_firmware_{build,native,audit}.txt. Documentos Cloud API
anteriores son históricos; no forman parte del arranque OPENWA MVP.

Estado actual: DEMO READY FIX cargado. Catálogo0/5 y colas vacías; Wi-Fi, HTTPS y WhatsApp conectados. MODE selecciona el último entrante; espacio automático solo de enviados confirmados o escuchados. Evidencia breve: ../validation_logs/demo_ready_fix/result.json.

