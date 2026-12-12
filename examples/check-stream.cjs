const { SVGPathData, SVGPathDataParser } = require(process.argv[2]);
const left = 'M0 0 L1.25e+1-2.5Z ';
const right = 'M9 8a5 7 0 011.25e+1-2.5z ';

function branches() {
  const parser = new SVGPathDataParser();
  return [parser.transform(cmd => cmd), parser.transform(cmd => cmd)];
}

function parseWhole() {
  const [a, b] = branches();
  return [SVGPathData.encode([...a.parse(left), ...a.finish()]),
    SVGPathData.encode([...b.parse(right), ...b.finish()])];
}

console.log('Whole branches', JSON.stringify(parseWhole()));
const [a, b] = branches();
const allA = [], allB = [];
try {
  a.parse('M0 0 L1.25e+1 ', allA);
  b.parse('M9 8a5 7 0 011.2', allB);
  a.parse('-2.5Z ', allA);
  b.parse('5e+1-2.5z ', allB);
  a.finish(allA);
  b.finish(allB);
  console.log('Interleaved branches', JSON.stringify([SVGPathData.encode(allA), SVGPathData.encode(allB)]));
} catch (err) {
  console.log('Interleaved branches', err.constructor.name, err.message);
}
