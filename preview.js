const wire = require(".");
class Marker {
  constructor(id) { this.id = id; }
}
const codec = wire.createCodec({preset: true});
codec.addExtPacker(42, Marker, mark => Buffer.from([mark.id]));
let annotations = 0, records = 0;
codec.addExtUnpacker(42, bytes => {
  annotations++;
  return {id: bytes[0]};
});
const input = wire.encode([new Marker(7), "试听回放", Buffer.alloc(1500, 21)], {codec});
const reader = new wire.Decoder({codec});
reader.on("data", () => records++);
for (let p = 0; p < input.length; p += 29) {
  reader.decode(input.subarray(p, p + 29));
}
reader.end();
console.log(`decoded_records=${records} annotation_callbacks=${annotations}`);
