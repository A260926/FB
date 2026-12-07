'use strict';
const fs=require('node:fs'),path=require('node:path'),http=require('node:http');
const Polyglot=require('../index.js'),{renderCards}=require('./render.js'),catalogs=require('../fixtures/catalogs.json');
// JSON embedded in a <script type="application/json"> block must not be able
// to close the block (escape `<`) and must escape the two JS line terminators.
const LINE_SEP=String.fromCharCode(0x2028),PARA_SEP=String.fromCharCode(0x2029),BACKSLASH=String.fromCharCode(92);
function embeddableJson(value){return JSON.stringify(value).replace(/</g,BACKSLASH+'u003c').replace(new RegExp(LINE_SEP,'g'),BACKSLASH+'u2028').replace(new RegExp(PARA_SEP,'g'),BACKSLASH+'u2029');}
function makeDocument(markup,state){const data=embeddableJson(state);return '<!doctype html><meta charset="utf-8"><title>Cart</title><main id="cards">'+markup+'</main><script type="application/json" id="bootstrap">'+data+'</script><script src="../out/polyglot.browser.js"></script><script src="../app/render.js"></script><script src="../public/client.js"></script><script>window.pageTranslator=PageClient.boot(JSON.parse(document.getElementById("bootstrap").textContent));</script>';}
function renderLegacy(options,count=2){const translator=new Polyglot(options);return makeDocument(renderCards(translator,count),Object.assign({},options,{count}));}
// Shared SSR consumer: both the legacy path and the per-request store path go
// through renderCards so translations are really produced by t().
function renderSnapshot(view,count){const markup=renderCards(view,count);return {markup,capsule:view.serializeUsed()};}
function createServer(options){const store=options&&options.store;const root=path.resolve(__dirname,'..');return http.createServer((req,res)=>{const url=new URL(req.url,'http://localhost');if(url.pathname==='/'){res.setHeader('content-type','text/html; charset=utf-8');const count=Number(url.searchParams.get('count')||2);if(store){const locale=url.searchParams.get('locale')||'en';const view=store.open(locale);const snapshot=renderSnapshot(view,count);res.end(makeDocument(snapshot.markup,{capsule:JSON.parse(snapshot.capsule),count:count}));}else{res.end(renderLegacy({locale:'en',phrases:catalogs.en},count));}return;}const file=path.resolve(root,'.'+url.pathname);if(!file.startsWith(root+path.sep)||!fs.existsSync(file)||!fs.statSync(file).isFile()){res.statusCode=404;res.end();return;}res.setHeader('content-type',file.endsWith('.js')?'text/javascript; charset=utf-8':'text/plain');fs.createReadStream(file).pipe(res);});}
module.exports={makeDocument,renderLegacy,renderSnapshot,createServer};
if(require.main===module)createServer().listen(Number(process.argv[2]||4173),'127.0.0.1',()=>console.log('http://127.0.0.1:4173'));
