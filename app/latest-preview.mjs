import {effectLatest} from '../vendor/nanostores/index.js';
import {renderRemote} from './resources.mjs';
export function mountLatestPreview(root,stores,{render=renderRemote,report=console.error}={}) {
  return effectLatest(stores,async(values,context)=>{
    const resource=await render(...values,{signal:context.signal});
    context.onCleanup(()=>resource.dispose());
    context.publish(()=>root.replaceChildren(resource.node));
  },{onError:report});
}
