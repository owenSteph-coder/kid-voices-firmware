> Guía de la integración conservada y adaptada al empaquetado. Para una instalación nueva seguir primero `../README.md`; las IP son ejemplos anonimizados.

# Kid Voices â€” FastAPI + OpenWA MVP

Se conserva FastAPI, SQLite, HTTPS de voz y el registro/heartbeat anterior.
La integraciÃ³n activa usa OpenWA5.12.1 local, sin Meta Developers/Cloud API ni tÃºneles.
[Arranque y prueba fÃ­sica](../openwa/README.md).

**DemostraciÃ³n real validada el24-11-2026:** grabaciÃ³n SET â†’ HTTPS â†’ nota de voz al
Ãºnico familiar â†’ respuesta WhatsApp â†’ LittleFS â†’ MODE. El usuario confirmÃ³ ambos
audios. Se corrigiÃ³ la resoluciÃ³n PN/LID manteniendo filtros de contacto/grupo.
FastAPI sigue en`https://192.168.1.20:8443`, con PC y placa en la misma LAN.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File C:\Kid_Voices\firmware\INICIAR_KID_VOICES.ps1
```

OpenWA:127.0.0.1:8080, clave local en openwa/private/secrets.json. SesiÃ³n y Ãºnico
familiar autorizado en ese directorio privado, con ACL y fuera del repositorio.
FastAPI: https://IP_PRIVADA_PC:8443; la placa debe compartir LAN. El script conserva
la CA privada existente, muestra el QR y arranca openwa_worker.py. Para recargar
cÃ³digo/configuraciÃ³n propios: aÃ±adir -ReiniciarServidor. No cambia firewall.

La API ESP32 sigue requiriendo HTTPS, X-Kid-Device y token de voz dedicado.
La CA pÃºblica estÃ¡ embebida en el firmware; claves TLS solo en private/tls.
El helper provision_voice_device.py configura el token oculto y la hora despuÃ©s
de cargar el firmware. Mantiene el Wi-Fi y el token de heartbeat anterior.

| Endpoint | FunciÃ³n |
|---|---|
| GET /health | Salud |
| POST /api/v1/devices/register y /heartbeat | Conectividad anterior |
| POST /api/v1/messages/upload | WAV autorizado, ID/SHA; encola OpenWA una vez |
| GET /api/v1/messages/inbox | PrÃ³ximo entrante pendiente |
| GET /api/v1/messages/{id}/audio | WAV validado por bloques |
| POST /api/v1/messages/{id}/ack | ConfirmaciÃ³n idempotente |
| GET /api/v1/messages/{id}/status | Estado privado y OpenWA |

openwa_bridge.py convierte con voice_audio.py/FFmpeg existente y llama sendPtt
con OGG/Opus. openwa_worker.py escucha SSE y recupera solo mensajes posteriores
a la autorizaciÃ³n del Ãºnico chat permitido. Ignora grupos, salientes propios,
no-PTT y otros contactos. decryptMedia entrega audio que se valida y convierte
a PCM mono16/16kHz; >5s se rechaza sin truncar. SQLite persiste colas, IDs, SHA y
estados. No hay escaneo/reenvÃ­o de archivos antiguos, ni borrado automÃ¡tico.
Un envÃ­o ambiguo se marca UNKNOWN para no generar otra nota automÃ¡ticamente.

Las rutas OpenWA v5 se comprobaron en el paquete instalado:
POST/api/messages/sendPtt, POST/api/media/decrypt, GET/api/contacts/get,
GET/api/messages/getAll y GET/api/events. No se publica la API de voz a Internet.
Los mÃ³dulos Cloud API anteriores permanecen inactivos como trabajo recuperable;
no ejecutar wa_worker.py/run_webhook.py ni configurar .env de Meta para este MVP.

Pruebas esenciales ejecutadas:46PASS (test_openwa.py + test_voice.py), conversiones
FFmpeg reales y transporte OpenWA simulado. Resultado:openwa-essential-results.xml;
log:../validation_logs/openwa_server_tests.txt. No repetir mÃ³dulos intactos.
Entorno .venv ya preparado; requirements.lock.txt conserva sus versiones.
La recepciÃ³n/envÃ­o y reproducciÃ³n reales se confirmaron durante la demostraciÃ³n;
el registro estÃ¡ en`../validation_logs/openwa_device_validation/result.json`.
Logs activos del worker en
../openwa/private/bridge.*.log, sin imprimir contacto, claves o audio.
