import {spawn} from 'node:child_process';
const [seconds,command,...args]=process.argv.slice(2);
if(!command||!Number.isFinite(Number(seconds))||Number(seconds)<=0)process.exit(2);
const child=spawn(command,args,{stdio:'inherit',detached:true});
let expired=false;
const timer=setTimeout(()=>{
  expired=true;
  console.error(`PROCESS_TIMEOUT command=${command}`);
  try{process.kill(-child.pid,'SIGKILL');}catch{}
},Number(seconds)*1000);
child.on('error',e=>{clearTimeout(timer);console.error(e.message);process.exit(127);});
child.on('exit',(code,signal)=>{clearTimeout(timer);process.exit(expired?124:(code??1));});
