"use strict";
const assert=require('node:assert/strict');
module.exports=async()=>{
  const {createRouter}=require('../.build/node_modules/router5');
  const r=createRouter([{name:'work',path:'/work/:workspace',paramTypes:{workspace:{
    encode:v=>String(v.value),decode:v=>({value:Number(v)}),equals:(a,b)=>a.value===b.value
  }},children:[{name:'search',path:'/search'}]}]);
  const matched=r.matchPath('/work/7/search');
  assert.equal(matched.params.workspace.value,7);
  assert.equal(r.buildPath('work.search',{workspace:{value:7}}),'/work/7/search');
  const another=r.matchPath('/work/7/search');
  assert.equal(r.areStatesEqual(matched,another,false),true);
};
