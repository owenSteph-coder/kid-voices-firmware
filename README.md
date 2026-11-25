# Kid Voices — firmware

Prototipo sin pantalla para intercambiar mensajes de voz entre un dispositivo
físico y un familiar autorizado. Este repositorio conserva el firmware completo
**OpenWA MVP — DEMO READY FIX** para **ESP32-S31-Korvo-1 V1.1**, junto con sus
pruebas, documentación e integración local FastAPI/OpenWA.

La organización respeta el proyecto que funciona: los módulos permanecen en
`main/`, registrados por su `CMakeLists.txt`. No se ha realizado una refactorización
a componentes independientes ni se han cambiado pines, audio o particiones.

## Estado de la versión

- Grabación y reproducción PCM16 mono, 16000 Hz, hasta cinco segundos.
- ES8389 abierto una vez; I²S/TDM Philips 4×16, captura MIC1/ADC1/RX slot 0.
- Procesamiento de voz con eliminación de DC, normalización limitada y pico PCM
  máximo 16384; reproducción con rampas y control de volumen existente.
- WAV persistentes en LittleFS, identificadores monotónicos, CRC, importación
  temporal y confirmación de integridad SHA256 durante transferencias.
- Wi-Fi y registro/heartbeat HTTP de laboratorio; **audio exclusivamente HTTPS**
  con token dedicado y verificación de certificado, identidad y fecha.
- Notas de voz bidireccionales mediante FastAPI y OpenWA v5.12.1 en el PC.
- MODE selecciona el último entrante válido. El espacio se libera solo cuando
  hace falta y únicamente de archivos enviados confirmados o escuchados completos.

El MVP anterior completó una prueba física SET → WhatsApp → respuesta → MODE,
con escucha confirmada. DEMO READY FIX compiló, se cargó y arrancó, con catálogo
vacío y consultas de inbox correctas. Sus cambios de selección/reclamación se
probaron de forma nativa; **no se atribuye a esa corrección una segunda validación
física completa que no consta**. Las evidencias anonimizadas están en
[`docs/testing`](docs/testing/README.md).

Identificación del binario desplegado durante esa preparación: **1277248 bytes**,
SHA256 `674de5d5373054246938d5ef14279d49bbea2ed1c78064c870ba3a32972686d2`.
Los binarios no se versionan. Una recompilación puede cambiar su hash por la CA
local, información de Git, rutas o fecha; el resultado de la verificación de este
repositorio se conserva por separado.

## Hardware y controles

ESP32-S31-Korvo-1 V1.1, ES8389, amplificadores NS4150B, micrófono integrado MIC1/U6
y parlante externo 4 Ω/2 W conectado a **J15, Right Speaker Output Port**.
Se utiliza el BSP oficial `espressif/esp32_s31_korvo_1` **1.1.0**. Los botones se
leen mediante el ADC compartido del BSP; no se tratan como GPIO independientes.

| Control | Función |
|---|---|
| SET mantenido | Grabar; soltar procesa, guarda y encola únicamente la grabación nueva si `voice enable-test` está activo |
| MODE corto | Reproducir el último mensaje recibido desde WhatsApp |
| MODE largo, 1,5 s | Reproducir la referencia de voz del SDK |
| VOL+ / VOL− | Selección manual de volumen validada, 60–86 |
| SET durante reproducción | Detener; esa pulsación no inicia otra grabación |

Sin mensaje entrante, MODE informa por consola y no reproduce un saliente.
Mantener siempre el límite de cinco segundos para la respuesta del familiar.

## Entorno reproducible

Entorno comprobado: Windows/PowerShell, ESP-IDF **6.2.0**, target **esp32s31**.
El SDK de trabajo es el commit
[`0e6b480f858c69862ffb6001d96e9eef74599a6e`](https://github.com/espressif/esp-idf/commit/0e6b480f858c69862ffb6001d96e9eef74599a6e).
Usar ese commit permite evitar suponer que cualquier instalación llamada 6.2
contiene el mismo soporte del chip. Referencia oficial:
[instalación y herramientas ESP32-S31](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s31/get-started/index.html).

Para recrear el SDK, instalar primero Git y los requisitos Windows de Espressif:

```powershell
git clone https://github.com/espressif/esp-idf.git C:\Espressif\esp-idf-s31
git -C C:\Espressif\esp-idf-s31 checkout 0e6b480f858c69862ffb6001d96e9eef74599a6e
git -C C:\Espressif\esp-idf-s31 submodule update --init --recursive
cd C:\Espressif\esp-idf-s31
.\install.bat esp32s31
. .\export.ps1
idf.py --version
```

También puede usarse el instalador oficial de Espressif con soporte de este chip.
El SDK y el toolchain son externos al repositorio. Las dependencias del firmware
se descargan con Component Manager según `main/idf_component.yml` y
`dependencies.lock`; no se incluyen `managed_components/` ni librerías descargadas.

## Obtener y preparar el proyecto

Clonar en una carpeta nueva; los comandos usan `C:\Kid_Voices\firmware` como ruta
de ejemplo. No clonar encima de una carpeta que ya contenga trabajo sin versionar.

```powershell
gh repo clone owenSteph-coder/kid-voices-firmware C:\Kid_Voices\firmware
cd C:\Kid_Voices\firmware
Set-ExecutionPolicy -Scope Process Bypass
. C:\Espressif\esp-idf-s31\export.ps1
```

`sdkconfig.defaults` reproduce la configuración del proyecto; `sdkconfig` es local
y está excluido. Se conservan target, flash de 16 MiB y tabla real, sin renombrar
las rutas esperadas por CMake.

### Entrada TLS local obligatoria antes de compilar

El CMake original incorpora `main/assets/kid_voices_test_ca.pem`. **Ni ese
certificado ni ninguna clave o sesión se publican**. Preparar material propio:

```powershell
py -3.13 -m venv integrations\server\.venv
.\integrations\server\.venv\Scripts\python.exe -m pip install -r integrations\server\requirements.lock.txt
# 127.0.0.1 sirve para compilar. Para la placa, usar la IPv4 privada real del PC.
.\integrations\server\.venv\Scripts\python.exe tools\prepare_local_tls.py --lan-ip 127.0.0.1
```

Las claves quedan en `integrations/server/private/tls/`, protegidas localmente;
solo su CA pública se incorpora al binario. Al cambiar de CA hay que reconstruir
y desplegar de forma deliberada. Renovar el certificado de servidor con la misma
CA no exige cambiar el firmware. No desactivar las comprobaciones TLS.

## Compilar, cargar y observar

**Compilar no carga firmware ni borra la placa.**

```powershell
cd C:\Kid_Voices\firmware
. C:\Espressif\esp-idf-s31\export.ps1
idf.py -B build build
```

Resultado esperado: `build/kid_voices_openwa_mvp.bin`. La aplicación debe caber
en factory, 0x200000 bytes. Consultar los argumentos generados antes de una carga.

Carga manual **solo si la placa ya utiliza esta tabla compatible**:

```powershell
idf.py -B build -p COM6 flash monitor
```

Para actualizar únicamente la aplicación y conservar bootloader/tabla existentes:

```powershell
idf.py -B build -p COM6 app-flash monitor
```

Monitor sin carga:

```powershell
idf.py -B build -p COM6 -b 115200 monitor
```

Salir con Ctrl+]. COM6 es el puerto del prototipo; sustituirlo si Windows asigna
otro. No usar `erase-flash` ni reformatear LittleFS como solución automática.
Si la tabla instalada es distinta, **no ejecutar flash**: evaluar primero la
migración y respaldar datos. Los informes históricos no autorizan borrar una placa.

## Wi-Fi, servidor y WhatsApp

Las credenciales se introducen por consola con entrada oculta, no se compilan:

1. `wifi config`, después `wifi connect` y `wifi status`.
2. Registro/heartbeat anterior: `server config`, `server status`, `server ping`.
   Su token HTTP de LAN es distinto del token de audio HTTPS.
3. Preparar FastAPI y OpenWA según
   [`integrations/README.md`](integrations/README.md). El PC y la placa comparten LAN.
4. `voice config` solicita URL privada HTTPS y token dedicado ocultos.
   El helper `provision_voice_device.py` puede generar/provisionar el token en RAM
   después de la carga manual, con el ID mostrado por `wifi status`.
5. Reloj válido mediante SNTP o `voice time UNIX_SECONDS` desde un PC fiable.
   `voice status` debe mostrar `configured=1`, `ready=1`, `clock_valid=1`.
6. `voice enable-test` autoriza solo futuras grabaciones de prueba. SET guarda y
   envía la nueva nota; no se escanean ni se transmiten archivos anteriores.

OpenWA escucha exclusivamente en `127.0.0.1:8080`, protegido por clave local.
FastAPI sirve audio en HTTPS sobre la IPv4 privada concreta del PC, puerto8443.
La vinculación es manual mediante el QR nativo de Chrome visible. Las sesiones
quedan en un directorio privado ignorado por Git. Solo se admite un contacto
autorizado, con vínculo PN/LID comprobado; grupos y mensajes propios se ignoran.
No se necesitan Meta Developers, WhatsApp Cloud API ni túneles públicos para el MVP.

## Mensajes y LittleFS

| Partición | Offset | Tamaño |
|---|---:|---:|
| nvs | 0x9000 | 0x6000 |
| phy_init | 0xF000 | 0x1000 |
| kv_messages | 0x110000 | 0xF0000, 960 KiB |
| factory | 0x200000 | 0x200000, 2 MiB |

Flash física/configurada: 16 MiB. Catálogo de hasta cinco mensajes de cinco
segundos según la capacidad y reserva disponibles. `storage`, `messages`,
`select ID` y `play ID` permiten inspección y reproducción por consola.
El borrado individual tiene confirmación. **`voice reset-demo confirmed` elimina
grabaciones y colas locales**: no usarlo para consultar estado ni durante una demo.
La limpieza del servidor también es una operación explícita independiente.

La liberación automática solo ocurre cuando hace falta espacio; conserva pendientes
y entrantes no escuchados. Archivos incompletos/corruptos se detectan; no hay
formateo automático de datos desconocidos. Las transferencias usan bloques de
1024 B, SHA256, recibos persistentes y reintentos; se conserva el WAV después de subirlo.

## Arquitectura y estructura

```text
main/                   Aplicación y 23 módulos C, sin reubicarlos
main/assets/            Referencia de voz SDK; CA de despliegue solo local
tests/                  Pruebas C y stubs de host
tools/                  Preparación de voz y TLS local
config/                 Ejemplos sin secretos
docs/architecture/      Módulos, tareas y propiedad del audio/almacenamiento
docs/audio/             Investigación y reproducción
docs/recording/         Grabación y procesamiento
docs/storage/           WAV y LittleFS
docs/connectivity/      Wi-Fi y transferencia HTTPS
docs/whatsapp/          Contexto WhatsApp e historia Cloud API
docs/hardware/          Botones y BSP
docs/partitioning/      Tabla y migración histórica
docs/testing/           Evidencias anonimizadas y verificación del repositorio
docs/history/           Versiones reales encontradas en los respaldos
archive/                Diagnóstico TDM y ejemplo Hello World, inactivos
integrations/           Fuentes FastAPI/OpenWA y sus locks
```

[`docs/architecture/README.md`](docs/architecture/README.md) detalla los módulos.
[`docs/INVENTORY.csv`](docs/INVENTORY.csv) enumera el contenido versionado.
Los informes de etapas anteriores se conservan como historia, no como instrucciones
de la configuración activa. No se versionan respaldos ni duplicados completos de SDK/build.

## Pruebas disponibles

Tras resolver dependencias con ESP-IDF, las pruebas nativas Windows requieren GCC:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tests\run_openwa.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tests\run_voice_messaging.ps1
# Suite histórica amplia, más lenta:
powershell -NoProfile -ExecutionPolicy Bypass -File tests\run_native.ps1
```

Servidor, desde `integrations/server`:

```powershell
.\.venv\Scripts\python.exe -m pytest -q
```

Las pruebas de host simulan hardware y transporte cuando corresponde; no prueban
por sí mismas sonido audible, potencia del parlante ni conectividad de una cuenta.
Los validadores antiguos que dependían de respaldos privados/rutas de este PC
no son pruebas portables y se excluyeron. No se inventaron resultados de ejecución.

## Límites conocidos

Prototipo de un dispositivo/un familiar, cinco segundos por nota y audio de prueba
autorizado. Los audios largos se rechazan sin recortarlos silenciosamente. RAM PCM
única de 160000 B; no se requiere PSRAM para ese búfer. OpenWA es automatización no
oficial de WhatsApp Web y depende de sus cambios; los envíos con resultado incierto
se retienen como `UNKNOWN` para evitar repeticiones automáticas. NVS no está cifrada,
la consola es local y el heartbeat HTTP permanece limitado al laboratorio. No hay
aplicación móvil, infraestructura pública ni funciones comerciales.

No se publica material de autenticación ni una licencia pública para el código
propio. Ver [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) para el asset del SDK
y las dependencias de terceros.
