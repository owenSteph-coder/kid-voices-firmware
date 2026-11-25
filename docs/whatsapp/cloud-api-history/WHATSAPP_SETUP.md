> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

# Configuración mínima de Meta para la demostración

Pendiente de intervención en la cuenta del usuario. No compartir secretos por
chat, capturas o logs. No se abrió acceso público ni se llamó realmente a Meta.

## 1. App y número de prueba

1. Entrar en [Meta Developers](https://developers.facebook.com/apps/) con tu cuenta.
   Crear una app con el caso de uso de WhatsApp y completar los requisitos que
   presente el panel, incluido el portfolio empresarial si lo solicita.
2. Abrir WhatsApp → Quickstart/API Setup. Usar el número de prueba oficial si
   está disponible en tu cuenta. Añadir y verificar **un único número familiar**
   de prueba. No migrar el WhatsApp personal para este ensayo.
3. Conservar localmente Phone Number ID, WABA ID y token de acceso con permiso
   `whatsapp_business_messaging`; obtener App Secret en configuración de la app.
   Seguir los permisos/activos que muestre Meta para ese token. Los tokens
   temporales caducan: comprobar su vigencia antes de la prueba.

Los nombres del panel y el acceso a recursos de prueba pueden variar por cuenta;
seguir [el inicio oficial](https://developers.facebook.com/documentation/business-messaging/whatsapp/get-started).
La configuración fija `v26.0`, disponible en la [tabla oficial consultada](https://developers.facebook.com/docs/graph-api/changelog/versions/).
Comprobar que tu app la admite; no se afirma que sea la versión más reciente.

## 2. Secretos locales y webhook

Copiar `C:\Kid_Voices\server\.env.example` a `.env` en ese mismo directorio.
Editar localmente estas variables; no introducirlas en argumentos de comandos:

```dotenv
WHATSAPP_ACCESS_TOKEN=
WHATSAPP_PHONE_NUMBER_ID=
WHATSAPP_WABA_ID=
WHATSAPP_APP_SECRET=
WHATSAPP_WEBHOOK_VERIFY_TOKEN=
WHATSAPP_GRAPH_VERSION=v26.0
WHATSAPP_ENABLE_REAL_IO=0
```

El verify token debe ser aleatorio y distinto de App Secret y access token.
`server`/`.env`/`private`/`data` están protegidos por exclusiones; mantener ACL
solo para tu usuario y SYSTEM, igual que los directorios privados ya preparados.
No copiar esos secretos al firmware. El parser `.env` no ejecuta shell.

```powershell
cd C:\Kid_Voices\server
.\.venv\Scripts\python.exe run_webhook.py --env-file .env
```

Esto abre **solo 127.0.0.1:9001**, no acceso público. Para recibir de Meta hace
falta un dominio HTTPS con certificado de CA pública y un proxy que publique
únicamente `/webhooks/whatsapp`; ejemplo: `deploy/webhook.nginx.conf.example`.
Alternativa de laboratorio: túnel HTTPS restringido a esta ruta, solo después
de autorizar proveedor/exposición. No publicar 8000, 8443, docs ni otras rutas.
La CA privada de la ESP32 no sirve para este webhook público: Meta requiere
[un certificado admitido](https://developers.facebook.com/docs/graph-api/webhooks/getting-started/).

**Este punto requiere elegir y autorizar un endpoint público; no se desplegó.**
Una vez autorizado, en el panel WhatsApp configurar callback
`https://TU_DOMINIO/webhooks/whatsapp` y el verify token local. Suscribir el campo
`messages` de WhatsApp Business Account y asociar la app al WABA cuando el panel
lo requiera. Confirmar GET challenge y probar eventos antes de enviar voz.

## 3. Vincular un familiar e iniciar la prueba

```powershell
cd C:\Kid_Voices\server
.\.venv\Scripts\python.exe wa_admin.py link-family kv-000000000001 --consent --authorized-test
```

El teléfono se pide oculto: dígitos internacionales E.164, sin `+` ni espacios.
El familiar debe escribir al número de prueba y el webhook debe registrar ese
evento: habilita la ventana de 24 h. Fuera de ella el job espera `WAIT_WINDOW`.

Tras verificar permisos, destinatario y audio de prueba autorizado, poner
`WHATSAPP_ENABLE_REAL_IO=1` **localmente**, sin publicar el archivo. Entonces:

```powershell
.\.venv\Scripts\python.exe wa_worker.py --env-file .env
```

Dejar el worker en su terminal. En otra, después de obtener `remote=...` del
`UPLOAD CONFIRMED` de la ESP32:

```powershell
.\.venv\Scripts\python.exe wa_admin.py queue ID_SERVIDOR --authorized-test
```

Se solicita oculto el mismo familiar. Confirmar llegada al WhatsApp y responder
una nota de voz de máximo cinco segundos. Más duración se rechaza, sin recorte.
La ESP32 debe descargarla, confirmar ACK y reproducirla mediante MODE.

Para detener: Ctrl+C en worker/webhook y `voice disable` en la placa. Para revocar
al familiar: `wa_admin.py revoke-family` (teléfono oculto); conserva los archivos.
No reintentar manualmente un job `UNKNOWN` sin comprobar si Meta ya lo envió.

Estado actual: estas instrucciones **no equivalen a validación de Meta**. Primero
configurar la app; después autorizar el HTTPS público; por último probar el ciclo
con una grabación adulta autorizada. Mantener los tres mensajes anteriores.
