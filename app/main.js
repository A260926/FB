const path=require('node:path');
const {createApplication}=require('./server');
const app=createApplication(path.resolve(process.env.FOLIO_STATE||'var/state.json'));
app.server.listen(Number(process.env.PORT||8080),'127.0.0.1',()=>console.log('Folio: http://127.0.0.1:'+app.server.address().port));
process.on('SIGINT',async()=>{await app.close();process.exit(0);});
