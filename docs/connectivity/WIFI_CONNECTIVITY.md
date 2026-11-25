> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

# KID VOICES - WIFI CONNECTIVITY V1

## Estado real — 2026-11-24

Migración autorizada y carga controlada completadas. `idf.py build` PASS.
Flash física/configurada16MiB; factory2MiB en0x200000. Binario1246544B,
libres850608B. Banner y ELF verificados por COM6.
Audio ES8389/TDM TX/RX inicializado; fuentes protegidas sin cambios.
LittleFS idéntico byte a byte tras programar, 2 mensajes válidos conservados,
mounted=1/initialized=1/can_record=1/limit=5. No se formateó ni borró el catálogo.
Después de la grabación física supervisada hay3 mensajes válidos,
incluido el nuevo mensaje3; los anteriores siguen conservados.

DHCP, registro HTTP y heartbeat: PASS en la placa, mediante entrada local oculta.
Recuperación del servidor y desconexión/reconexión manual Wi-Fi: PASS.
Grabación/guardado/reproducción con red activa: PASS.
Persistencia y autoconexión tras HardReset: PASS.
Escucha acústica confirmada: PASS_USER_CONFIRMED.
Servidor local activo en `http://192.168.1.20:8000`; GET /health PASS.22tests PASS. No se envían grabaciones.
Estado detallado/mediciones/pendientes: WIFI_CONNECTIVITY_VALIDATION.json.
Informe y pruebas reales: MIGRATION_REPORT.md. Tabla y recuperación: PARTITION_MIGRATION.md.

## Respaldos de esta migración

- Código/build/dependencias/servidor: `C:\Kid_Voices\backups\wifi_connectivity_v1_before_migration_20261124_115105`; 17166archivos,
  SHA256 completo e inventario verificados. Respaldos anteriores intactos.
- Imagen física16MiB y segunda adquisición comparativa: `C:\Kid_Voices\backups\wifi_flash_migration_20261124_124133`.
  SHA256 de ambas: `83aa568a90a2d66ac884524dd059572a70d875069e6f379764b8c11bd42b39aa`.
- NVS, PHY, bootloader, tabla, app vieja y LittleFS individuales con hashes.
- Recuperación solo de bootloader/tabla; nunca restaurar toda la flash encima
  de mensajes recientes. Consultar PARTITION_MIGRATION.md antes de recuperar.

## Arquitectura

| Módulo nuevo | Responsabilidad |
|---|---|
| kv_net_policy | Configuración validada y máquinas de estados portables Wi-Fi/servidor |
| kv_device_config | Un blob versionado en namespace NVS `kvnet`; identidad estable por eFuse MAC |
| kv_wifi | APIs oficiales ESP-NETIF/Wi-Fi y cola breve de eventos |
| kv_net_protocol | JSON acotado, contrato de respuestas y payloads sin audio |
| kv_http_client | Adaptador esp_http_client, sin redirecciones, timeout3s, respuesta≤384B |
| kv_network | Único propietario de NVS/configuración, radio y HTTP; tarea7168B prioridad2 |
| kv_network_console | Entrada oculta y comandos que solo publican solicitudes a la cola |

`app_main()` inicializa primero el audio validado, crea la tarea de red y conserva
la cola/gestión de botones. `kv_console` registra dos familias adicionales sin
cambiar comandos de almacenamiento. Todos los archivos kv_audio, botones,
normalización, buffer, máquina de estados, WAV, gestor de mensajes y LittleFS se
conservan completos, comprobados contra el respaldo.

La tarea de red no recibe punteros PCM ni APIs del catálogo. HTTP bloqueante corre
solo en esa tarea, nunca en callbacks, botones o tarea de audio. Los callbacks
Wi-Fi copian eventos a una cola de8 elementos, sin esperar. Otra cola de3 solicitudes
separa consola y red. Las colas llenas se informan, no bloquean al audio. Falta de
memoria/red/configuración no llama ESP_ERROR_CHECK ni reinicia la aplicación desde
estos módulos. Se evita repetir asignaciones tras una inicialización parcial fallida.

ESP-NETIF usa `ESP_NETIF_DEFAULT_WIFI_STA()`, que habilita cliente DHCP. Se replica
la secuencia oficial con `esp_netif_new`, `esp_netif_attach_wifi_station` y
`esp_wifi_set_default_wifi_sta_handlers`, comprobando retornos para evitar los
assert/abort de la fábrica de conveniencia. Wi-Fi se inicializa al primer intento;
sin configuración la radio no se arranca. Se establece WIFI_MODE_STA,
WIFI_BAND_MODE_2G_ONLY, b/g/n, WPA2 mínimo y SAE BOTH. No se crea un punto de acceso.

NVS: `nvs_flash_init`, sin recuperación mediante borrado automático aunque devuelva
NO_FREE_PAGES/NEW_VERSION. Solo se guarda `kvnet/config`, blob validado con versión1
y longitudes acotadas. NVS aporta su integridad y actualización resistente a cortes;
no se escribe ningún dato de red en LittleFS. La caché de credenciales del driver
se evita con nvs_enable=0 y WIFI_STORAGE_RAM; las conserva nuestra configuración.
Si NVS no puede cargarse, se publica ERROR y audio/almacenamiento siguen independientes.

## Estados, conexión y recuperación

Wi-Fi: DISCONNECTED, CONNECTING, CONNECTED, ERROR. CONNECTED requiere IP obtenida
y asociación comprobada. Un intento sin IP tiene límite20s. Pérdida/timeout/rechazo
produce esperas1,2,4,8,16s; tras seis fallos entra ERROR y espera60s antes de reintentar
un ciclo. No hay bucles rápidos. `wifi disconnect` desactiva reconexión y autoconexión
guardadas. Los eventos tardíos sin conexión deseada no reactivan la radio.

Servidor: salud → registro → heartbeat cada30s por defecto. Son peticiones
secuenciales y acotadas; si falla transporte, contrato o estado HTTP se vuelve a
salud/registro con backoff1..30s. 401/403 espera60s. Reinicio del servidor se recupera
sin reiniciar el audio;409 pide repetir registro. La disponibilidad es la última
observación, no una garantía entre heartbeats.

HTTP solo admite `http://IP_PRIVADA:PUERTO` sin ruta, usuario, query, DNS ni octetos
ambiguos con ceros iniciales. IPs RFC1918 y loopback para tests; en placa127.0.0.1
es la propia ESP32, no el PC. Se deshabilitan redirecciones para no reenviar tokens.
Solo health es anónimo. Registro/heartbeat usan Authorization:Bearer token propio.
Se requiere HTTP200, Content-Type JSON, ok=true e ID/service esperado. Se rechazan
JSON truncado, anidado, con miembros duplicados o respuestas>384B. cJSON1.7.19~2
se incorpora mediante el gestor oficial; versiones/hashes previos se conservan.

## Consola y configuración

| Comando | Efecto |
|---|---|
| wifi status | Estado, configuración presente, autoconexión, IP, RSSI, ID y memoria |
| wifi config | Solicita SSID y contraseña SIN ECO; guarda sin conectar automáticamente |
| wifi connect | Activa conexión/reconexión y guarda autoconexión para próximos arranques |
| wifi disconnect | Desconecta y desactiva autoconexión persistente |
| wifi forget | Vista previa; token de confirmación30s |
| wifi forget confirm TOKEN | Elimina lógicamente SOLO credenciales Wi-Fi si token válido; conserva servidor/mensajes |
| server config | Solicita ocultos URL y token64hex; guarda en NVS |
| server status | Configurado/disponible/registrado, último HTTP/rc, intervalo y memoria; token oculto |
| server ping | Adelanta consulta de salud cuando hay IP y servidor configurado |
| server interval SEGUNDOS | Guarda intervalo10..3600; por defecto30 |

Las configuraciones NO admiten credenciales en argumentos. Escribir solo
`wifi config` o `server config` y esperar cada prompt oculto. Los campos no entran
en historial linenoise ni se imprimen. Enter acepta, retroceso corrige sin eco,
Ctrl+C/ESC cancela y hay timeout90s por campo. No usar paste multilínea sin esperar
prompts. SSID1..32bytes, passphrase8..63ASCII o PSK64hex; redes abiertas/WEP y
Enterprise fuera del alcance. Usar red2.4GHz WPA2-Personal o WPA2/WPA3 compatible.

Configurar en reposo y sin grabación/reproducción; escribir NVS implica actividad
de flash. Los tests físicos deben comprobar además la latencia de calibración/radio
y ausencia de overflow mientras la red se conecta o cae. No se afirma validación
de concurrencia RF/audio por el hecho de pasar pruebas nativas.

## Seguridad de prototipo

Las credenciales reales se introducen solo localmente mediante entrada oculta. El token aleatorio64hex se genera en RAM, se aprovisiona localmente y se entrega al prompt oculto de la placa; en SQLite solo queda el hash.
No se transmite SSID/contraseña, audio, contenido del catálogo ni información personal.
Payload: ID, versión de firmware, uptime e intervalo.

La consola serial no está autenticada y NVS no está cifrado. Acceso físico/lectura
de flash puede recuperar secretos; el borrado lógico no garantiza borrado forense
de páginas antiguas. Credenciales también deben existir en RAM para reconectar;
se limpian temporales, pero no se garantiza eliminación de todas las copias internas.
No registrar sesiones de aprovisionamiento ni habilitar logs de depuración del
driver HTTP/Wi-Fi. Nuestro código oculta tokens/SSID/password y silencia el tag
HTTP_CLIENT; Wi-Fi INFO se reduce porque puede imprimir SSID.

HTTP LAN no cifra token ni autentica criptográficamente al servidor. Se limita a
red de confianza, sin audio enviado; producción requiere TLS, NVS cifrado y
aprovisionamiento seguro. No se abre Internet, reglas de firewall o túneles.

## Servidor y pruebas ejecutadas

Código y venv en `C:\Kid_Voices\server`; instrucciones en server/README.md.
FastAPI con SQLite persistente, token por ID almacenado como hash, sin tokens reales
en repositorio. Endpoints health/register/heartbeat. El lanzador acepta solo una
IPv4 privada concreta o loopback, sin0.0.0.0. Los tests abren solo loopback y cierran
el servicio. El servidor de pruebas queda activo solo enhttp://192.168.1.20:8000, sin bind público.

Pruebas nativas (`tests/run_native.ps1`): PASS de audio y LittleFS,734 cortes simulados
más6 de contador; red100000 ciclos; política Wi-Fi/IP/reintentos/credenciales inválidas;
HTTP30s/recuperación, límites/configuración/JSON y adaptadores HTTP/NVS reales con
dobles de sus APIs. Se simulan timeout, servidor no disponible,301/401, respuestas
incorrectas, errores de cabeceras/asignación/cleanup y NVS. No prueban el driver RF
ni la interacción de radio/audio en la placa.

Servidor:22 tests PASS, incluidos HTTP real por TCP loopback, registro/heartbeat,
autenticación inválida, reinicio/persistencia y reconexión. Tokens/datos sintéticos.
Resultados reproducibles en validation_logs/wifi_connectivity_v1_migration_20261124/native_results.txt y server/migration-test-results.xml.
Resumen de resultados ejecutados: tests/WIFI_CONNECTIVITY_RESULTS.md.

Archivos modificados: CMakeLists.txt, main/CMakeLists.txt, main/idf_component.yml,
sdkconfig, dependencies.lock, main/hello_world_main.c, main/kv_console.c, README.md
y tests/run_native.ps1. Añadidos: los siete módulos de la tabla (c/h), pruebas
network_test/http_client_test/device_config_test y headers host de prueba,
verify_wifi_build.py, WIFI_CONNECTIVITY.md/VALIDATION.json y server/ completo.
Se instaló cJSON mediante Component Manager; no se editaron fuentes de componentes.

## Compilación, memoria y pruebas físicas

```powershell
cd C:\Kid_Voices\firmware
Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass
. C:\Espressif\esp-idf-s31\export.ps1
idf.py build
idf.py -p COM6 -b 115200 monitor
```

Binario: `C:\Kid_Voices\firmware\build\kid_voices_wifi_connectivity.bin`.
Los argumentos nuevos sitúan app0x200000, bootloader0x2000 y tabla0x8000.
En una placa NO migrada se requiere el procedimiento protegido, no cargar la app
en su ubicación antigua0x10000. No usar erase-flash ni imagen de LittleFS.

DIRAM estática134780B, restante de enlace368964B
antes del heap. Buffer PCM160000B y pila audio6144B conservados; tarea red7168B.
Las mediciones reales MEM están en los registros de consola y JSON; el remanente
del enlazador no equivale al heap libre con Wi-Fi activo. PSRAM no habilitada.

1. `storage`/`messages`: confirmar catálogo previo, espacio y can_record.
2. Entrada oculta local para SSID/clave, URL y token propio; nunca en chat/log/argv.
3. `wifi status`: CONNECTED, IP DHCP, RSSI. `server status`: registrado/HTTP200.
4. SET mantenido graba; soltar procesa/guarda. MODE corto reproduce; MODE largo
   referencia; VOL+/−60..86; SET durante reproducción detiene. Probar con heartbeats.
5. Detener/reiniciar servidor y perder/restaurar AP por separado; verificar
   reconexión, audio disponible, sin overflow, reset ni pérdida de mensajes.
6. Reiniciar placa y verificar persistencia del catálogo y autoconexión configurada.

No confundir desconexión manual con una pérdida real del AP. No declarar el audio
validado en esta migración sin confirmación acústica del usuario. Los registros
identifican por separado los casos ejecutados y los pendientes.

## Fuentes verificadas

- SDK local6.2: examples/wifi/getting_started/station/main/station_example_main.c;
  se reutiliza el orden de inicialización, NO su recuperación por erase ni logs de password.
- components/esp_wifi/include/esp_wifi.h, esp_wifi_default.h y src/wifi_default.c:
  bandas, almacenamiento RAM, errores y configuración STA/DHCP.
- components/nvs_flash/include/nvs.h y nvs_flash.h: blob/commit y errores.
- components/esp_http_client/include/esp_http_client.h y Kconfig: timeout, eventos,
  redirección y compilación HTTP.
- [Wi-Fi ESP32-S31 oficial](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s31/api-reference/network/esp_wifi.html).
- [cJSON oficial1.7.19~2](https://components.espressif.com/components/espressif/cjson/versions/1.7.19~2/readme).
- [FastAPI seguridad](https://fastapi.tiangolo.com/tutorial/security/first-steps/)
  y APIs instaladas verificadas mediante22 pruebas, no ejemplos sin ejecutar.
