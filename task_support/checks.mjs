import assert from 'node:assert/strict';
export function makeCheck(){
 let count=0;
 const check={};
 for(const name of ['ok','equal','notEqual','deepEqual','notDeepEqual','throws','doesNotThrow','strictEqual','rejects','doesNotReject'])check[name]=(...args)=>{count++;return assert[name](...args)};
 check.skip=()=>{throw new Error('Skipping a case is not allowed')};
 return {check,count:()=>count};
}
