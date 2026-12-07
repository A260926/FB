import {serve} from './server.mjs';
const server=await serve(Number(process.env.PORT||8080));console.log(`http://127.0.0.1:${server.address().port}`);
