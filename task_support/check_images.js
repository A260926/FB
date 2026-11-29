const fs = require('fs');
const path = require('path');
for (const name of ['raw.ppm', 'filtered.ppm']) {
  const buf = fs.readFileSync(path.join(process.argv[2], name));
  let i = 0;
  const space = c => [9, 10, 11, 12, 13, 32].includes(c);
  function token() {
    while (i < buf.length) {
      if (space(buf[i])) { i++; continue; }
      if (buf[i] === 35) { while (i < buf.length && buf[i] !== 10) i++; continue; }
      break;
    }
    const start = i;
    while (i < buf.length && !space(buf[i]) && buf[i] !== 35) i++;
    if (start === i) throw Error(`missing token: ${name}`);
    return buf.subarray(start, i).toString('ascii');
  }
  const magic=token(), w=Number(token()), h=Number(token()), max=Number(token());
  if (!['P3','P6'].includes(magic) || !Number.isInteger(w) || !Number.isInteger(h) || w<16 || h<16 || w*h>10000000 || max!==255) throw Error(`bad header: ${name}`);
  if (magic==='P6') {
    if (!space(buf[i])) throw Error('missing raster separator');
    if (buf[i]===13 && buf[i+1]===10) i+=2; else i++;
    if (buf.length-i!==3*w*h) throw Error(`bad raster length: ${name}`);
  } else {
    for (let n=0; n<3*w*h; n++) {
      const v=Number(token());
      if (!Number.isInteger(v)||v<0||v>255) throw Error(`bad sample: ${name}`);
    }
    while (i<buf.length && space(buf[i])) i++;
    if (i!==buf.length) throw Error(`extra data: ${name}`);
  }
  process.stdout.write(`IMAGE_COMPLETE ${name} ${w}x${h}\n`);
}
