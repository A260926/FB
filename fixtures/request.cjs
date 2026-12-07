'use strict';
const boundary='material-fixture-CHECK';
exports.boundary=boundary;
exports.build=function build(parts) {
  const out=[];
  for(const p of parts) {
    const disposition='Content-Disposition: form-data; name="'+p.name+'"'+(p.filename===undefined?'':'; filename="'+p.filename+'"');
    out.push(Buffer.from('--'+boundary+'\r\n'+disposition+'\r\n'+(p.encoding?'Content-Transfer-Encoding: '+p.encoding+'\r\n':'')+'\r\n'));
    out.push(Buffer.isBuffer(p.body)?p.body:Buffer.from(p.body || ''));
    out.push(Buffer.from('\r\n'));
  }
  out.push(Buffer.from('--'+boundary+'--\r\n'));
  return Buffer.concat(out);
};
exports.parts=[{name:'label',body:'summer'},{name:'asset',filename:'keep.bin',body:Buffer.from([65,83,83,69,84,0,255,10])},{name:'asset',filename:'reject.bin',body:'NOPE rejected payload'},{name:'asset',filename:'tail.bin',body:'ASSET tail'}];
