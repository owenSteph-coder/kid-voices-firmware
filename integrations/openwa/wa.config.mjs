import { readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const root=path.dirname(fileURLToPath(import.meta.url));
const secret=JSON.parse(readFileSync(path.join(root,'private','secrets.json'),'utf8'));
export default {
  sessionId:'kid-voices-mvp',
  host:'127.0.0.1', port:8080, apiKey:secret.apiKey,
  userDataDir:path.join(root,'private','profile'),
  sessionDataPath:path.join(root,'private','session'),
  sessionDataEncryptionKeyFile:path.join(root,'private','session.key'),
  executablePath:'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe',
  // Visible Chrome pairing succeeded where the rendered/headless attempt failed.
  browser:{download:'never'}, headless:false,
  qrTimeout:0, authTimeout:120, qrLogSkip:true,
  logConsole:false, logConsoleErrors:false, logLevel:'warn', disableSpins:true,
  skipUpdateCheck:true, dashboard:true, ezqr:true,
};
