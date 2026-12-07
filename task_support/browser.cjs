// Use the fixed offline runtime on macOS arm64; CHROME_BIN may select another installed browser.
const fs=require('node:fs'),path=require('node:path'),cp=require('node:child_process'),crypto=require('node:crypto');
const digest=b=>crypto.createHash('sha256').update(b).digest('hex');
exports.resolve=function(root,work){
 if(process.env.CHROME_BIN){if(!fs.existsSync(process.env.CHROME_BIN))throw Error('CHROME_BIN does not exist');return process.env.CHROME_BIN;}
 const vendor=path.join(root,'vendor/headless-shell');
 if(process.platform==='darwin'&&process.arch==='arm64'){
  const m=JSON.parse(fs.readFileSync(path.join(vendor,'source.json'),'utf8'));
  const data=Buffer.concat(m.parts.map(p=>{const b=fs.readFileSync(path.join(vendor,p.path));if(b.length!==p.size||digest(b)!==p.sha256)throw Error('browser archive integrity '+p.path);return b;}));
  if(data.length!==m.archive_size||digest(data)!==m.archive_sha256)throw Error('browser archive integrity');
  const zip=path.join(work,'browser.zip');fs.writeFileSync(zip,data);
  const r=cp.spawnSync('unzip',['-q',zip,'-d',work],{encoding:'utf8'});if(r.status!==0)throw Error('offline browser extraction failed: '+r.stderr);
  return path.join(work,'chrome-headless-shell-mac-arm64/chrome-headless-shell');
 }
 const candidates=['/usr/bin/chromium','/usr/bin/chromium-browser','/usr/bin/google-chrome','/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'];
 const found=candidates.find(p=>fs.existsSync(p));if(!found)throw Error('Chrome/Chromium is required on this platform; set CHROME_BIN');return found;
};
