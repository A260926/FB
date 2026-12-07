import {createDocumentStores} from '../app/stores.mjs';
import {mountSyncPreview} from '../app/sync-preview.mjs';
import {batch} from '../vendor/nanostores/atom/index.js';
import {equal} from './assert.mjs';
export async function run() {
  const root=document.querySelector('#root'),stores=createDocumentStores();
  const panel=mountSyncPreview(root,stores);
  equal(root.textContent,'light: Design review','initial real DOM');
  batch(()=>{stores[0].set('Updated');stores[1].set('dark')});
  equal(root.textContent,'dark: Updated','batched real DOM');
  panel.stop();equal(root.childNodes.length,0,'dispose removes owned node');
  return {ok:true,checks:3,summary:'real DOM synchronous preview and disposal'};
}
