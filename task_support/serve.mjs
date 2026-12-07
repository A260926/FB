import {build} from './build.mjs';
import {serve} from './server.mjs';
await build();
const {url}=await serve(Number(process.env.PORT??8080));
console.log(`Open ${url}/demo/index.html`);
