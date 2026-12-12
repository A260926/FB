const { parse, parseSync } = require(process.argv[2]);
const contents = 'WEBVTT\r\n\r\n00:00:01.000 --> 00:00:03.000\r\n安静 🎧';
const splitAt = contents.indexOf('🎧') + 1;
const stream = parse();
const seen = [];
stream.on('data', node => seen.push(node));
stream.on('end', () => {
    console.log('same_text=' + (seen.at(-1)?.data.text === parseSync(contents).at(-1)?.data.text));
    console.log('stream_text=' + seen.at(-1)?.data.text);
});
stream.write(contents.slice(0, splitAt));
stream.end(contents.slice(splitAt));

const paused = parse();
const block = '00:00:04.000 --> 00:00:05.000\n外景旁白\n\n';
paused.end(Buffer.from('WEBVTT\n\n'+block.repeat(32)));
setImmediate(() => {
  console.log('paused_nodes=' + (paused.readableLength ?? paused._readableState.length));
  paused.resume();
});
