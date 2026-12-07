import {effect} from '../vendor/nanostores/effect/index.js';
import {createTextResource} from './resources.mjs';
export function mountSyncPreview(root,stores,{render=createTextResource}={}) {
  const stop=effect(stores,(...values)=>{
    const resource=render(...values);
    root.replaceChildren(resource.node);
    return ()=>resource.dispose();
  });
  return {stop};
}
