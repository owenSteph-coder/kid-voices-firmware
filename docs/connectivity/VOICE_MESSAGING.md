> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

# KID VOICES - VOICE MESSAGING V1

Estado al 24-11-2026: implementado y compilado; pruebas en PC aprobadas.
**No cargado en la placa. Meta y la nueva transferencia requieren validación real.**
La base WIFI CONNECTIVITY V1 conserva su validación física anterior.

## Qué se implementó

- Salida: WAV local → HTTPS por bloques de 1024 bytes → SQLite; SHA256,
  identificador estable, recibo comprobado, cola persistente NVS y reintentos.
  El WAV local permanece. Ningún archivo existente se encola automáticamente.
- Entrada: consulta cada 30 s → descarga limitada → WAV/PCM/tamaño/SHA256 →
  `.part`, sincronización y rename → ACK. El vínculo remoto/local se persiste
  antes de crear el archivo; los reintentos no generan otra copia.
- Catálogo: `INCOMING` y `LOCAL_OUTGOING`. MODE corto reproduce el mensaje
  guardado más reciente mediante el motor existente, sin reproducción automática.
- WhatsApp oficial: subida Ogg/Opus, envío, webhook firmado, recepción, conversión
  y estados persistentes. Requiere configuración explícita; está deshabilitado.

## Arquitectura preservada

`kv_messaging.c` ejecuta TLS en una tarea separada de prioridad 1, stack 12288 B.
`kv_msg_journal.c` mantiene el diario NVS con CRC; `kv_msg_protocol.c` valida
respuestas acotadas. `kv_transfer.h` conecta esa tarea con el propietario de
audio/archivos. `kv_message_manager.c` exporta e importa WAV por bloques.
`kv_message_service.c` ejecuta las operaciones de archivos y NVS cuando audio
está libre; no ejecuta HTTP. Una solicitud humana conserva prioridad frente al
siguiente bloque. El búfer de grabación sigue siendo único: 160000 B.

Se compararon con el respaldo 12 funciones de hardware/DSP, la tabla de volumen,
los botones y 153 archivos de BSP/códec/button: sin cambios. Permanecen TDM Philips
4×16, 16 kHz, MIC1/ADC1/RX slot 0, normalización y límites de volumen existentes.
La única opción nueva de `sdkconfig` es `CONFIG_ESP_HTTP_CLIENT_ENABLE_HTTPS=y`.
No cambió `dependencies.lock`, la tabla de particiones ni la configuración Wi-Fi.

## Límites y protección

WAV de intercambio canónico: cabecera de 44 B, PCM mono 16 bits LE/16000 Hz,
1..80000 muestras, máximo 160044 B y pico absoluto 16384. Los metadatos/CRC del
WAV local se preservan en LittleFS y no viajan como PCM. No hay segundo búfer PCM.
LittleFS mantiene máximo 5 mensajes y reserva de espacio; lleno implica rechazo,
sin borrar anteriores. Cola: 10 registros de salida y 10 recibos de entrada.
`voice cancel-send ID` libera el registro de salida, conservando el WAV. SQLite
admite 100 mensajes por dispositivo sin eliminación automática.

La API de voz exige HTTPS, token de voz dedicado y autorización de audio de
prueba. No reutiliza el token del heartbeat HTTP. Verifica CA privada, identidad
`kid-voices.local` y fechas; necesita reloj válido. NVS no está cifrada y la consola
es local: esta versión es para demostración controlada, no despliegue público.
Las claves TLS y la base están protegidas por ACL local y no se incluyen en el
firmware. No se abrió ningún túnel ni se transmitieron grabaciones reales.

## Compilación y carga MANUAL

Respaldo único de esta fase, verificado: `C:\Kid_Voices\backups\wifi_connectivity_working_v1`.
Incluye fuentes, configuración, componentes, binarios, servidor y snapshot SQLite.
17181 archivos / 675517748 B; `VERIFICATION.json` y `SHA256SUMS.csv` registran
el resultado y hashes. Para recuperar fuentes, copiar a una carpeta nueva;
no sobrescribir una base activa. Los respaldos anteriores permanecen intactos.

```powershell
cd C:\Kid_Voices\firmware
. C:\Espressif\esp-idf-s31\export.ps1
idf.py build
# SOLO cuando decidas cargarlo; no se ejecutó durante esta fase:
idf.py -p COM6 -b 115200 flash
idf.py -p COM6 -b 115200 monitor
```

Binario: `C:\Kid_Voices\firmware\build\kid_voices_voice_messaging.bin`.
1271504 B, SHA256 `ab0fe9d9d6ae5e93b2531043c38314af53adf283c5139c1f93ba6da39b5567d3`.
Factory: 0x200000/0x200000, libres 825648 B. Los argumentos verificados escriben
bootloader 0x2000, tabla 0x8000 y app 0x200000; no NVS/PHY/LittleFS.
No usar `erase-flash`, `init-storage` ni volver a formatear.

## Primera demostración: una placa y un familiar

1. Configurar Meta y el webhook según [WHATSAPP_SETUP.md](../whatsapp/cloud-api-history/WHATSAPP_SETUP.md).
2. Tras carga manual, comprobar banner, `storage`, `messages`, `wifi status`.
   Deben conservarse los tres mensajes previos. No iniciar si aparecen errores.
3. PC y placa deben compartir LAN. Aprovisionar HTTPS con el helper indicado
   en [el README del servidor](../../integrations/server/README.md). `voice status` debe indicar
   `configured=1`, `ready=1`, `clock_valid=1`; activar `voice enable-test`.
4. Grabar una voz adulta de prueba autorizada manteniendo SET y soltar antes de
   5 s. Anotar su ID nuevo con `messages`; no escoger los tres anteriores.
5. Ejecutar `voice send ID_NUEVO authorized-test`. Esperar `UPLOAD CONFIRMED`,
   anotar su `remote=ID_SERVIDOR`; el WAV debe seguir en el catálogo.
6. En el PC, encolar ese ID para el único familiar con `wa_admin.py queue`,
   según la guía Meta. El familiar debe haber escrito al número de prueba
   para abrir la ventana de atención. El worker envía el audio autorizado.
7. Responder desde WhatsApp con voz de **máximo 5 s**. Esperar
   `DOWNLOAD COMMITTED` y `INBOX ACKNOWLEDGED`; `voice inbox` adelanta la consulta.
   Verificar un único archivo `INCOMING` y pulsar MODE para escucharlo.

Tres anteriores + una grabación + una respuesta = cinco plazas. No crear además
un tono sintético si se quiere realizar esta demostración sin borrar archivos.
`voice send-test` es una alternativa de ensayo sintético que ocupa una plaza;
no reproduce ni envía los archivos anteriores. `voice disable` suspende las
transferencias; SET mantiene la parada de reproducción existente.

Si la LAN no tiene NTP, el helper configura la hora desde el PC. Alternativa:
introducir `voice time UNIX_SECONDS` con la hora UTC actual; nunca desactivar TLS.
Tras reiniciar, repetir sincronización si todavía no hay NTP.

## Verificación realizada y pendiente

- Build incremental ESP-IDF 6.2/esp32s31 y verificación de checksum/SHA de imagen:
  PASS. DIRAM estática: 137924 B; resto del enlazador: 365820 B antes del heap.
- 79 pruebas de servidor: PASS. Incluyen TLS TCP real, certificados incorrectos,
  subida cortada, hashes, duplicados, reinicio, cuota y conversión FFmpeg real.
- Pruebas nativas nuevas: 8591215 comprobaciones de transferencia/diario,
  156 interrupciones/torn writes de entrada y parser de protocolo: PASS.
  Las regresiones críticas de audio/almacenamiento/red también pasaron; no se
  repiten por el cambio de prioridad del MVP.
- Meta: únicamente transporte simulado; HMAC, autorización de familiar, media,
  ventana cerrada, estados y errores probados. No llamadas reales.
- HTTPS privado del PC `/health` y rechazo 401 sin token: PASS. Las tablas de
  voz reales siguen vacías; identidad/hash del token de red anterior conservados.
- Pendiente en placa: subida/descarga, reinicio con transferencia pendiente,
  interrupción de servidor/Wi-Fi, grabación y MODE durante tráfico, y heap mínimo/
  bloque máximo en `voice status`. TLS requiere heap transitorio estimado
  32–80 KiB; **no medido aún en esta versión**.

Resultados estructurados: [VOICE_MESSAGING_VALIDATION.json](VOICE_MESSAGING_VALIDATION.json).
Evidencias principales en `C:\Kid_Voices\validation_logs\voice_messaging_*` y
`server/voice-messaging-all-results.xml`. No se abrió COM6 en esta fase.
