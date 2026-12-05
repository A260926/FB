import assert from 'node:assert/strict';
export const cases=[];
let assertions=0;
export function caseOf(group,name,run){ cases.push({group,name,run}); }
export function check(value,message){ assertions++; assert.ok(value,message); }
export function count(){ return assertions; }
