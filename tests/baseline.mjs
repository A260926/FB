import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {createDocumentStores} from '../app/stores.mjs';
import {mountSyncPreview} from '../app/sync-preview.mjs';
import {batch} from '../vendor/nanostores/atom/index.js';
import {onMount} from '../vendor/nanostores/lifecycle/index.js';
import {cleanStores} from '../vendor/nanostores/clean-stores/index.js';
import {createAppServer} from '../server/http.mjs';
import {recordRoot,recordResource} from './record-root.mjs';
export async function runBaseline() {
  const fixture=JSON.parse(await readFile(new URL('../fixtures/document.json',import.meta.url)));
  const stores=createDocumentStores(fixture.text,fixture.theme),root=recordRoot();
  let mounts=0,unmounts=0,renders=0,disposals=0;
  onMount(stores[0],()=>{mounts++;return()=>unmounts++});
  const panel=mountSyncPreview(root,stores,{render:(text,theme)=>{
    renders++;return recordResource(`${theme}: ${text}`,()=>{disposals++});
  }});
  assert.equal(root.textContent,'light: Design review');assert.equal(mounts,1);
  batch(()=>{stores[0].set('Revised');stores[1].set('dark')});
  assert.equal(root.textContent,'dark: Revised');assert.equal(renders,2);assert.equal(disposals,1);
  assert.deepEqual(stores.map(s=>s.lc),[1,1]);
  panel.stop();assert.deepEqual(stores.map(s=>s.lc),[0,0]);assert.equal(disposals,2);
  cleanStores(...stores);assert.equal(unmounts,1);
  const {server}=createAppServer();
  await new Promise((resolve,reject)=>{server.once('error',reject);server.listen(0,'127.0.0.1',resolve)});
  try {
    const response=await fetch(`http://127.0.0.1:${server.address().port}/api/render?text=Revised&theme=dark`);
    assert.deepEqual(await response.json(),{text:'dark: Revised',characters:7});
  } finally {server.closeAllConnections();await new Promise(resolve=>server.close(resolve))}
  return {checks:10,summary:'sync effect renders=2; disposals=2; listeners=0/0; mount/unmount=1/1; real HTTP preview characters=7; DOM=control-flow-only'};
}
