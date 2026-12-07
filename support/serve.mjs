import {server}from './server.mjs';import {fileURLToPath}from 'node:url';
const root=fileURLToPath(new URL('../',import.meta.url)).replace(/\/$/,''),s=server(root);s.listen(Number(process.env.PORT||8080),'127.0.0.1',()=>console.log('http://127.0.0.1:'+s.address().port));
