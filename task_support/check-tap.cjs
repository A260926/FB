'use strict';
const a=require('node:assert/strict');
module.exports=function check(output,min,names=[]){
 const count=Number(output.match(/^# tests (\d+)$/m)?.[1]),pass=Number(output.match(/^# pass (\d+)$/m)?.[1]);
 a.ok(count>=min&&pass===count,'all fixed and added tests must run and pass');
 for(const name of ['fail','skipped','cancelled'])a.match(output,new RegExp('^# '+name+' 0$','m'));
 for(const name of names){a.ok(output.includes('# Subtest: '+name+'\n'),'missing named test '+name);a.ok(output.split('\n').some(line=>/^ok \d+ - /.test(line)&&line.endsWith(' - '+name)),'named test did not pass: '+name);}
 return count;
};
