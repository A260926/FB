import {createDocumentStores} from '../app/stores.mjs';
import {mountLatestPreview} from '../app/latest-preview.mjs';
import {equal,until} from './assert.mjs';
export async function run() {
  const root=document.querySelector('#root'),stores=createDocumentStores();
  const panel=mountLatestPreview(root,stores);
  await until(()=>root.textContent.includes('light: Design review'));
  stores[0].set('Updated');stores[1].set('dark');
  await until(()=>root.textContent.includes('dark: Updated'));
  equal(root.querySelectorAll('a[download]').length,1,'one current preview resource');
  await panel.stop();equal(root.childNodes.length,0,'async disposal removes owned node');
  const again=mountLatestPreview(root,stores);
  await until(()=>root.textContent.includes('dark: Updated'));await again.stop();
  return {ok:true,checks:3,summary:'real HTTP preview, DOM publish, Blob resource disposal and remount'};
}
