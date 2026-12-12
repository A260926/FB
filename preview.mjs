import {feature, quantize} from "./src/index.js";

const route = {type: "LineString", arcs: [0]};
const points = Array.from({length: 5000}, (_, i) => [20 + i % 3 / 100, 28, i < 2500 ? 8 : 11]);
const topology = {type: "Topology", arcs: [points], objects: {route}};
const packed = quantize(topology, {scale: [1, 1], translate: [0, 0]});
console.log("raw samples =", points.length, "encoded samples =", packed.arcs[0].length);
console.log("decoded altitude sequence =", feature(packed, "route").geometry.coordinates.map(p => p[2]));
