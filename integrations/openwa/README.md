> Guía de la integración conservada y adaptada al empaquetado. Para una instalación nueva seguir primero `../README.md`; las IP son ejemplos anonimizados.

# Kid Voices â€” OpenWA MVP

Arranque local:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File C:\Kid_Voices\firmware\INICIAR_KID_VOICES.ps1
```

OpenWA5.12.1 estÃ¡ fijado en package.json/package-lock.json. Node26.13.1 y npm11.20.0
ya estaban instalados; se reutiliza FFmpeg7.1 del entorno Python existente.
Easy API escucha solo en127.0.0.1:8080, con clave local. FastAPI mantiene HTTPS
privado en la IPv4 del PC:8443. No necesita Meta Developers ni tÃºneles.
Fuentes: [Easy API v5](https://openwa.dev/docs/getting-started/easy-api) y
[sendPtt/media](https://openwa.dev/docs/guides/media); firmas contrastadas con
el paquete instalado. No se usan ejemplosv4.

La ventana QR permite vincular WhatsApp. La sesiÃ³n, perfil de Chrome, clave y
contacto estÃ¡n en private/, protegido por ACL y excluido del repositorio.
No borrar private/ si quieres conservar la sesiÃ³n. Para cambiar el Ãºnico familiar:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File C:\Kid_Voices\firmware\INICIAR_KID_VOICES.ps1 -ConfigurarContacto
```

Introduce cÃ³digo de paÃ­s y nÃºmero sin + ni espacios. La cuenta vinculada y el
familiar deben ser diferentes y tener un chat existente. Tras guardar un cambio,
repetir el arranque con -ReiniciarServidor para recargar el worker/configuraciÃ³n.

DespuÃ©s de cargar MANUALMENTE el firmware OPENWA MVP, con PC y placa en la misma
LAN, cerrar monitor y aprovisionar una sola vez el token HTTPS dedicado:

```powershell
cd C:\Kid_Voices\firmware\integrations\server
.\.venv\Scripts\python.exe provision_voice_device.py --device kv-000000000001 --url https://IP_PRIVADA_ACTUAL:8443 --port COM6 --enable-test
```

Abrir monitor. `voice status` debe indicar configured=1, enabled_test=1, ready=1
y clock_valid=1. SET mantenido graba; al soltar procesa, guarda y encola SOLO
esa grabaciÃ³n nueva. Logs: AUTO TEST OUTBOX, UPLOAD CONFIRMED; worker OUTGOING_SENT.
Responder desde el Ãºnico familiar con nota de voz <=5s; esperar DOWNLOAD COMMITTED
/INBOX ACKNOWLEDGED y pulsar MODE. MODE solo reproduce el Ãºltimo entrante.
VOL+/âˆ’, referencia MODE largo y parada SET conservan su comportamiento.

No se encolan los tres archivos anteriores ni se reenvÃ­an entradas. Solo usar voz
adulta autorizada o seÃ±al sintÃ©tica. Hay cinco plazas locales: tres anteriores +
una prueba saliente + una respuesta. Al llenarse no se elimina nada automÃ¡ticamente.
Audios >5s se rechazan sin recorte. Duplicados se suprimen por ID/SHA; envÃ­os con
resultado incierto quedan UNKNOWN para revisar el chat antes de reintentar.
`voice disable` detiene transferencias de la placa. No ejecutar init-storage.

**ValidaciÃ³n fÃ­sica completada el24-11-2026:** SET grabÃ³/enviÃ³; el familiar confirmÃ³
recepciÃ³n y escucha; su respuesta se descargÃ³ con SHA/ACK y MODE la reprodujo con
calidad/volumen confirmados. Se corrigieron el contacto de prueba y su vÃ­nculo
PN/LID de entrada. Los tres originales siguen vÃ¡lidos; catÃ¡logo5/5, sin borrado
automÃ¡tico. FastAPI y OpenWA siguen activos; COM6 libre.

Respaldo Ãºnico verificado: backups/voice_messaging_before_openwa_v1. CompilaciÃ³n
incremental PASS; 46 pruebas esenciales servidor y pruebas firmware especÃ­ficas
PASS. Pruebas especÃ­ficas de la correcciÃ³n PN/LID:13PASS. Se cargÃ³ solo la app,
sin tocar particiones ni LittleFS. Evidencia breve:
`../validation_logs/openwa_device_validation/result.json`.
