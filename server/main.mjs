import {createServer} from './http.mjs';const s=createServer();s.listen(Number(process.env.PORT||8080),'127.0.0.1',()=>console.log('http://127.0.0.1:'+s.address().port));
