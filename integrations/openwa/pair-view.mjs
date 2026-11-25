// Local QR viewer. Pairing material stays inside the ACL-protected directory.
import {createRequire} from 'node:module';
import {writeFileSync} from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
const require=createRequire(import.meta.url);
const QRCode=require('qrcode-terminal/vendor/QRCode');
const root=path.dirname(fileURLToPath(import.meta.url));
let last='';
for (;;) {
  let content='<p>Esperando a OpenWA…</p>', state='waiting';
  try {
    const h=await (await fetch('http://127.0.0.1:8080/health',{signal:AbortSignal.timeout(3000)})).json();
    state=h.session?.ready?'READY':h.session?.state||'waiting';
    if (h.session?.ready) content='<h2>WhatsApp vinculado</h2><p>Puedes cerrar esta ventana.</p>';
    else if (h.qr && typeof h.qr==='string') {
      const qr=new QRCode(-1,1); qr.addData(h.qr); qr.make();
      const size=qr.getModuleCount(); let cells='';
      for(let y=0;y<size;y++) for(let x=0;x<size;x++) if(qr.isDark(y,x)) cells+=`<rect x="${x+4}" y="${y+4}" width="1" height="1"/>`;
      content=`<svg width="440" height="440" viewBox="0 0 ${size+8} ${size+8}" shape-rendering="crispEdges"><rect width="100%" height="100%" fill="white"/><g fill="black">${cells}</g></svg><p>WhatsApp → Dispositivos vinculados → Vincular un dispositivo</p>`;
    } else content='<p>Esperando el QR de WhatsApp…</p>';
  } catch { /* local runtime still starting */ }
  writeFileSync(path.join(root,'private','pair.html'),`<!doctype html><html lang="es"><meta charset="utf-8"><meta http-equiv="refresh" content="3"><title>Kid Voices - vincular WhatsApp</title><style>body{font:18px system-ui;text-align:center;margin:30px;background:#fafafa}svg{max-width:85vw;max-height:70vh}</style><h1>Kid Voices — OpenWA</h1>${content}</html>`);
  if(state!==last){console.log('Pairing state:',state);last=state;}
  if(state==='READY') break;
  await new Promise(resolve=>setTimeout(resolve,2000));
}
