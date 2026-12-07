'use strict';
function walk(n) { if(n===0)return 1;return walk(n-1)+walk(n-1); }
let total=0;
const timer=setInterval(()=>{for(let i=0;i<30;i++)total+=walk(9);},1);
process.on('SIGTERM',()=>{clearInterval(timer);process.exit(0);});
