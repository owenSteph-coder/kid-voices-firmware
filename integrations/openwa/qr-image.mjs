// Render the CURRENT local pairing QR with the already installed QR encoder.
import {createRequire} from 'node:module';
import {writeFileSync} from 'node:fs';
import {deflateSync,crc32} from 'node:zlib';
import {fileURLToPath} from 'node:url';
import path from 'node:path';
const require=createRequire(import.meta.url),QRCode=require('qrcode-terminal/vendor/QRCode');
const h=await (await fetch('http://127.0.0.1:8080/health',{signal:AbortSignal.timeout(4000)})).json();
if(h.session?.ready){console.log('WhatsApp already linked; no QR needed.');process.exit(0);}
if(typeof h.qr!=='string'||!h.qr.length)throw Error('QR not available yet');
const qr=new QRCode(-1,1);qr.addData(h.qr);qr.make();
const modules=qr.getModuleCount(),scale=8,size=(modules+8)*scale;
const raw=Buffer.alloc((size+1)*size,255);
for(let y=0;y<size;y++){
  const row=y*(size+1);raw[row]=0;
  for(let x=0;x<size;x++){
    const mx=Math.floor(x/scale)-4,my=Math.floor(y/scale)-4;
    raw[row+1+x]=mx>=0&&my>=0&&mx<modules&&my<modules&&qr.isDark(my,mx)?0:255;
  }
}
function chunk(name,data){const t=Buffer.from(name),len=Buffer.alloc(4),sum=Buffer.alloc(4);len.writeUInt32BE(data.length);sum.writeUInt32BE(crc32(Buffer.concat([t,data]))>>>0);return Buffer.concat([len,t,data,sum]);}
const hdr=Buffer.alloc(13);hdr.writeUInt32BE(size);hdr.writeUInt32BE(size,4);hdr[8]=8;
const png=Buffer.concat([Buffer.from([137,80,78,71,13,10,26,10]),chunk('IHDR',hdr),chunk('IDAT',deflateSync(raw)),chunk('IEND',Buffer.alloc(0))]);
writeFileSync(path.join(path.dirname(fileURLToPath(import.meta.url)),'private','qr-current.png'),png);
console.log('Current pairing QR rendered locally; pairing data not logged.');
