'use strict';
const a=require('node:assert/strict');
function parts(response,ranges,entity){
 a.equal(response.status,206);const type=response.headers['content-type'];a.match(type,/^multipart\/byteranges; boundary=[!#$%&'*+.^_`|~0-9A-Za-z-]+$/);
 const boundary=type.slice(type.indexOf('boundary=')+9);a.ok(!('content-range'in response.headers));const output=[];
 for(const [start,end] of ranges){output.push(Buffer.from('--'+boundary+'\r\nContent-Type: application/octet-stream\r\nContent-Range: bytes '+start+'-'+end+'/'+entity.length+'\r\n\r\n'),entity.subarray(start,end+1),Buffer.from('\r\n'));}
 output.push(Buffer.from('--'+boundary+'--\r\n'));const expected=Buffer.concat(output);a.equal(Number(response.headers['content-length']),expected.length);a.deepEqual(response.body,expected);return expected;
}
module.exports={parts};
