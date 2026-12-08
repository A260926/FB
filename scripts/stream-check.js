"use strict"
// Feeds sample files through iconv.getDecoder() in small random chunks, the way
// they arrive from sockets, and compares with decoding the whole file at once.
// Also reports V8 heap bytes allocated per input byte while chunk-feeding
// (after warm-up, lowest of 7 passes).
//
//   node scripts/stream-check.js                       # all files in examples/
//   node scripts/stream-check.js file.log:gb18030 ...  # explicit file:encoding
//   options: --max-chunk N (default 16)  --trials N (default 20)  --seed N
var fs = require("fs")
var path = require("path")
var v8 = require("v8")
var iconv = require("..")

var args = process.argv.slice(2)
var opt = { maxChunk: 16, trials: 20, seed: 1 }
var inputs = []
for (var a = 0; a < args.length; a++) {
  if (args[a] === "--max-chunk") opt.maxChunk = +args[++a]
  else if (args[a] === "--trials") opt.trials = +args[++a]
  else if (args[a] === "--seed") opt.seed = +args[++a]
  else {
    var k = args[a].lastIndexOf(":")
    inputs.push({ file: args[a].slice(0, k), enc: args[a].slice(k + 1) })
  }
}
if (!inputs.length) {
  var dir = path.join(__dirname, "..", "examples")
  inputs = [
    { file: path.join(dir, "gateway-gb18030.log"), enc: "gb18030" },
    { file: path.join(dir, "pos-shift_jis.csv"), enc: "shift_jis" },
    { file: path.join(dir, "chat-utf16be.txt"), enc: "utf16be" }
  ]
}

function prng (seed) {
  var s = seed >>> 0
  return function (n) { s = (Math.imul(s, 1103515245) + 12345) >>> 0; return (s >>> 8) % n }
}
function split (buf, maxChunk, seed) {
  var r = prng(seed); var out = []
  for (var i = 0; i < buf.length;) { var n = 1 + r(maxChunk); out.push(buf.subarray(i, i + n)); i += n }
  return out
}
function feed (enc, chunks) {
  var d = iconv.getDecoder(enc); var parts = []
  for (var i = 0; i < chunks.length; i++) parts.push(d.write(chunks[i]))
  parts.push(d.end() || "")
  return parts.join("")
}
function feedCount (enc, chunks) {
  var d = iconv.getDecoder(enc); var n = 0
  for (var i = 0; i < chunks.length; i++) n += d.write(chunks[i]).length
  return n + (d.end() || "").length
}

var bad = 0
inputs.forEach(function (inp) {
  var buf = fs.readFileSync(inp.file)
  var whole = iconv.decode(buf, inp.enc)
  var mism = 0; var first = null
  for (var t = 0; t < opt.trials; t++) {
    var got = feed(inp.enc, split(buf, opt.maxChunk, opt.seed + t))
    if (got !== whole) {
      mism++
      if (!first) {
        var p = 0; while (p < got.length && got[p] === whole[p]) p++
        first = "seed " + (opt.seed + t) + ": " + got.length + " chars vs " + whole.length + ", first difference at char " + p
      }
    }
  }
  var chunks = split(buf, opt.maxChunk, opt.seed)
  for (var w = 0; w < 5; w++) feedCount(inp.enc, chunks)
  var samples = []
  for (var r = 0; r < 7; r++) {
    var before = v8.getHeapStatistics().total_allocated_bytes
    feedCount(inp.enc, chunks)
    samples.push((v8.getHeapStatistics().total_allocated_bytes - before) / buf.length)
  }
  samples.sort(function (x, y) { return x - y })
  bad += mism
  console.log(path.basename(inp.file) + " [" + inp.enc + "] " + buf.length + " bytes, " + chunks.length + " chunks")
  console.log("  chunked vs whole: " + mism + "/" + opt.trials + " splits differ" + (first ? " (" + first + ")" : ""))
  console.log("  heap bytes allocated per input byte (chunked): " + samples[0].toFixed(2))
})
process.exitCode = bad ? 1 : 0
