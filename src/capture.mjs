import {spawn} from 'node:child_process';
import Client from '../vendor/inspect_client.cjs';
export async function capture(milliseconds=80) {
 const child=spawn(process.execPath,['--inspect=127.0.0.1:0','fixtures/workload.cjs'],{stdio:['ignore','ignore','pipe']});
 const client=new Client();client.on('error',()=>{});let timer;
 try {
  const port=await new Promise((resolve,reject)=>{let text='';timer=setTimeout(()=>reject(new Error('inspector startup timeout')),5000);child.once('error',reject);child.stderr.on('data',b=>{text+=b;const match=text.match(/127\.0\.0\.1:(\d+)/);if(match){clearTimeout(timer);resolve(Number(match[1]));}});});
  await client.connect(port,'127.0.0.1');
  await client.callMethod('Profiler.enable',{});await client.callMethod('Profiler.setSamplingInterval',{interval:100});
  await client.callMethod('Profiler.start',{});await new Promise(r=>setTimeout(r,milliseconds));
  const {profile}=await client.callMethod('Profiler.stop',{});return profile;
 } finally {clearTimeout(timer);client._socket?.destroy();client.reset();child.kill('SIGTERM');}
}
