> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

# WhatsApp Cloud API — integración del MVP

Implementada exclusivamente con la API oficial Meta y `httpx`, sin WhatsApp Web.
Estado: pruebas simuladas aprobadas; cuenta y webhook real pendientes.

## Ruta de audio y estados

`ESP32 → HTTPS privado → SQLite → wa_admin queue → wa_worker → Graph API`.
`Meta webhook → SQLite → wa_worker → WAV validado → inbox HTTPS → ESP32 → MODE`.

`server/whatsapp.py` agrupa cliente Graph, asociaciones autorizadas y worker.
`voice_store.py` realiza commits atómicos de BLOB+metadatos SQLite. Un ID local y
SHA repetidos devuelven el recibo anterior; contenido distinto bajo ese ID falla.
El WAV local no se elimina al confirmar la subida. El envío a un familiar exige
otra selección explícita mediante `wa_admin.py queue`; no se reenvían grabaciones
ni archivos antiguos automáticamente.

La salida convierte WAV a Ogg/Opus mono con `voice_audio.py`, sube a `/{phone}/media`
y envía `type=audio`, `audio.id`, `voice=true`. Este formato de nota de voz está
documentado por [Meta](https://developers.facebook.com/documentation/business-messaging/whatsapp/messages/audio-messages).
La entrada pide metadatos de media y una URL fresca en cada intento; verifica
tamaño, SHA256 de webhook/API/descarga y convierte a PCM16 mono/16 kHz. La API
de media y sus URLs temporales se describen en [la referencia oficial](https://developers.facebook.com/documentation/business-messaging/whatsapp/business-phone-numbers/media).

`voice_audio.py` usa FFmpeg del wheel fijado `imageio-ffmpeg==0.6.0`, sin instalar
ejecutables globales. Decodifica solo desde pipe, con demuxers conocidos,
`protocol_whitelist=pipe`, timeout y límites. Rechaza más de 5 s, sin recortar
silenciosamente; limita el pico PCM de salida a 16384. Entrada comprimida limitada
a 16 MiB; WAV máximo 160044 B. Ver [protocolos FFmpeg](https://ffmpeg.org/ffmpeg-protocols.html).

Jobs salientes: `PENDING → WAIT_WINDOW` si no hay ventana; después
`SUBMITTING → SENT → DELIVERED/READ/PLAYED` mediante eventos; fallos se conservan.
La implementación espera un mensaje entrante del familiar para abrir la ventana
de 24 h; no envía plantillas automáticamente. [Regla oficial de atención y consentimiento](https://developers.facebook.com/documentation/business-messaging/whatsapp/messages/send-messages).
La disponibilidad de estados finales depende de los eventos reales de Meta.

El `wamid` y los eventos entrantes son únicos en SQLite. Una respuesta perdida
después de enviar a Meta deja `UNKNOWN`; no se vuelve a enviar automáticamente
porque podría duplicar el mensaje. Requiere revisar evidencias/estado en Meta.
Esto evita prometer entrega «exactamente una vez» en una API externa.

## Seguridad indispensable

- Webhook separado: `webhook_app.py` solo GET/POST `/webhooks/whatsapp`.
  GET compara verify token; POST exige HMAC-SHA256 del cuerpo crudo con App Secret,
  comparación constante y cabecera `X-Hub-Signature-256`. Máximo 64 KiB.
  [Verificación oficial](https://developers.facebook.com/docs/graph-api/webhooks/getting-started/).
- Valida WABA/Phone Number ID, familiar vinculado con consentimiento y modo test;
  deduplica y persiste antes de descargar. No descarga en el callback HTTP.
- Descarga solo HTTPS de hosts Meta permitidos, sin redirecciones ni URLs elegidas
  por el usuario. Nunca reenvía el bearer a otro dominio.
- Worker con lock exclusivo, reintentos acotados y cola persistente. No borra
  audios cuando hay errores o cuotas llenas.
- Solo la ruta webhook se podrá publicar tras autorización; la API ESP32 sigue
  en LAN/TLS con token independiente. El archivo nginx es una preparación,
  no un servicio desplegado. No hay túnel público activo.
- No se han usado credenciales Meta reales ni audios infantiles. Para el MVP,
  autorizar una sola voz de prueba adulta y un solo familiar.

Configuración breve: [WHATSAPP_SETUP.md](WHATSAPP_SETUP.md).
