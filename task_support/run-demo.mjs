import {spawnSync} from 'node:child_process';
const r=spawnSync('go',['run','-tags','taskfeature','./cmd/rotation-demo'],{stdio:'inherit',timeout:30000});if(r.error)console.error(r.error.message);process.exit(r.status===0&&!r.error?0:1);
