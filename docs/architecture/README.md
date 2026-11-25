# Arquitectura del firmware activo

`hello_world_main.c` es el punto de entrada histórico del nombre de archivo;
su aplicación real es `kid_voices_openwa_mvp`. Inicializa botones, audio, red,
mensajería y consola, y transforma eventos de botones en controles.

| Módulo | Responsabilidad |
|---|---|
| kv_buttons | Botones ADC mediante BSP; callbacks breves y cola FreeRTOS |
| kv_audio | Único dueño del códec, I²S TX/RX, tarea de audio y búfer de voz |
| kv_audio_pcm | Empaquetado PCM/TDM, rampas, generadores y estadísticas |
| kv_voice_state | Máquina IDLE/RECORDING/MESSAGE_READY/PLAYING/ERROR y gestos |
| kv_record_buffer | Capacidad y límites de grabación en RAM |
| kv_voice_process | DC, métricas, silencio, normalización y límites numéricos |
| kv_wav | Cabeceras WAV, metadatos locales y CRC |
| kv_fs / kv_fs_posix | Interfaz de archivos y adaptador POSIX |
| kv_storage | Montaje LittleFS, geometría y protección de inicialización |
| kv_message_manager | Catálogo, IDs monotónicos, validación y lectura/escritura |
| kv_message_service | Operaciones del propietario, último entrante y reclamación segura |
| kv_storage_commands | Parser y confirmación de operaciones de almacenamiento |
| kv_console | Consola UART y registro de comandos |
| kv_net_policy | Políticas Wi-Fi/HTTP, límites y programación de reintentos |
| kv_net_protocol | Identidad estable y contratos de registro/heartbeat |
| kv_device_config | Configuración NVS sin credenciales incorporadas |
| kv_wifi | Adaptación al Wi-Fi y eventos ESP-IDF |
| kv_http_client | Transporte de registro/heartbeat |
| kv_network | Tarea de conectividad, DHCP y supervisión del servidor |
| kv_network_console | Entrada oculta de credenciales y comandos de red |
| kv_messaging | Tarea HTTPS, colas persistentes, ACK, descargas y control de demo |
| kv_msg_journal | Diario con CRC, pendientes y vínculo remoto/local |
| kv_msg_protocol | Parseo acotado y validación de respuestas de voz |
| kv_transfer.h | Solicitudes entre mensajería y propietario del almacenamiento |

## Flujo

```mermaid
flowchart LR
  B[Botones ADC / BSP] --> Q[Cola de controles]
  Q --> A[Tarea de audio y estado]
  MIC[MIC1 / ADC1 / RX slot 0] --> A
  A --> P[Procesamiento PCM mono16k]
  P --> FS[LittleFS / WAV]
  FS <--> X[Solicitudes de archivo por bloques]
  X <--> N[Tarea HTTPS / diario NVS]
  N <--> S[FastAPI / SQLite]
  S <--> W[OpenWA local]
  W <--> F[Familiar autorizado]
  FS --> A
  A --> DAC[ES8389 / NS4150B / J15]
```

La red no ejecuta callbacks de audio ni crea otro canal I²S. Los archivos y la
persistencia NVS que compiten con captura/reproducción se coordinan con el dueño
existente. El estado de mensaje disponible se actualiza tras recuperar o publicar
el diario. MODE carga el entrante válido más reciente, no el último saliente.

Para dejar espacio se elimina el archivo elegible más antiguo solo cuando es
necesario. Un entrante se marca escuchado tras finalizar reproducción con éxito,
sin parada; un saliente requiere confirmación de recepción del servidor. Esa
confirmación no significa que el familiar lo haya escuchado. Los pendientes y
no escuchados permanecen protegidos.
