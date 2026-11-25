# Servicios del PC

Estas carpetas conservan los módulos FastAPI/OpenWA que acompañan al firmware.
No forman parte del binario ESP32 y no se incluyen sesiones, claves, bases de
datos ni grabaciones. Las rutas de empaquetado del lanzador y TLS se adaptaron
al repositorio; el proyecto de trabajo original permanece intacto.

## Preparación

Requisitos usados: Python3.13, Node26.13.1 y npm11.20.0. OpenWA está fijado en
5.12.1 y FFmpeg7.1 se obtiene de `imageio-ffmpeg==0.6.0`, sin instalación global.

```powershell
cd C:\Kid_Voices\firmware
py -3.13 -m venv integrations\server\.venv
.\integrations\server\.venv\Scripts\python.exe -m pip install -r integrations\server\requirements.lock.txt
cd integrations\openwa
npm.cmd ci --no-audit --no-fund
cd ..\..
.\integrations\server\.venv\Scripts\python.exe tools\prepare_local_tls.py --lan-ip 192.168.1.20
powershell -NoProfile -ExecutionPolicy Bypass -File .\INICIAR_KID_VOICES.ps1 -HostLan 192.168.1.20
```

La IP es un ejemplo: usar la dirección privada del PC en la misma LAN que la placa.
El lanzador abre OpenWA solo en loopback8080, protege su clave, muestra el QR y
permite introducir **Device ID real y un contacto de prueba** localmente.
Escanear desde WhatsApp → Dispositivos vinculados. La vinculación manual en Chrome
visible es la configuración que funcionó. No introducir números reales en fuentes.

`openwa/mvp.example.json` es solo una plantilla sin datos privados. El formulario
genera `openwa/private/mvp.json` y la clave local se genera con `init-private.mjs`.
Después de guardar el contacto, repetir el lanzador si todavía no estaba arrancado
el worker. Al cambiar configuración usar `-ReiniciarServidor`. No se abre Internet.

## Aprovisionamiento del dispositivo

Primero obtener `wifi status` en la consola y aprovisionar el registro base:

```powershell
cd integrations\server
.\.venv\Scripts\python.exe admin.py provision YOUR_DEVICE_ID
```

El token de registro se introduce oculto tanto aquí como en `server config` de
la placa. No incluirlo en argumentos/logs. Después de la carga manual y con el
monitor cerrado, aprovisionar el token HTTPS independiente:

```powershell
.\.venv\Scripts\python.exe provision_voice_device.py --device YOUR_DEVICE_ID --url https://192.168.1.20:8443 --port COM6 --enable-test
```

El registro/heartbeat anterior usa HTTP8000. Si se desea comprobar también ese
canal de laboratorio, iniciar en otra terminal:

```powershell
.\.venv\Scripts\python.exe run_server.py --host 192.168.1.20 --port 8000
```

`server config` usará entonces `http://192.168.1.20:8000`; el audio mantiene
HTTPS8443 y un token diferente. El lanzador principal no inicia este listener
HTTP adicional. Todos los valores de IP son ejemplos y deben ajustarse a la LAN.

Ese helper genera el token de voz en RAM, guarda solo su hash y configura la hora;
no encola grabaciones. El registro base requiere conocer previamente su token
para `server config`; no se provee una credencial universal.

SET guarda/envía una nota nueva; el familiar responde hasta5s; tras
`DOWNLOAD COMMITTED`/`INBOX ACKNOWLEDGED`, MODE corto reproduce el entrante.
No se reenvían históricos ni grupos. Un resultado `UNKNOWN` se revisa antes de
reintentar. `voice disable` suspende transferencias; Ctrl+C detiene servicios
iniciados manualmente. Los procesos del lanzador se registran en su directorio privado.

Los módulos `whatsapp.py`, `wa_worker.py` y `webhook_app.py` se conservan como
historia de Cloud API y no se ejecutan en el MVP OpenWA. No configurar sus secretos
ni abrir un webhook público para esta demostración.

La reproducción de una nueva instalación requiere aprovisionamiento y pruebas
físicas propias. No se afirma haber vinculado o probado otra cuenta durante la
preparación del repositorio.
