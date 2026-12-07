import assert from 'node:assert/strict';
import { AsyncLocalStorage } from 'node:async_hooks';
const active=new AsyncLocalStorage();const groups=new Map();
const required=['timeline','layout','validation','compat'];
export function check(condition,message='contract check'){const state=active.getStore();assert(state,'check must run inside group');state.checks++;assert.ok(condition,message);}
export async function group(name,fn){assert(required.includes(name),'unknown group');assert(!groups.has(name),'duplicate group');const state={checks:0,complete:false};groups.set(name,state);await active.run(state,fn);assert(state.checks>0,'group has no checks');state.complete=true;}
process.once('beforeExit',()=>{for(const name of required){const s=groups.get(name);if(!s?.complete||!s.checks){console.error('INCOMPLETE_GROUP '+name);process.exitCode=1;return;}console.log(`TASK_GROUP ${name} checks=${s.checks} COMPLETE`);}console.log('TASK_ALL_GROUPS_COMPLETE');});
