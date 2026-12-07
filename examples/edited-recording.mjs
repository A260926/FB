#!/usr/bin/env node
// Packages a real recording (raw AVC video + optional AAC audio) using the 'preserve' first-timestamp behavior and
// the edit list shipped in fixtures/edit-options.json. The compressed payloads are passed through untouched: the edit
// list only selects what is shown, it does not copy, reorder or re-encode any sample.
//
// Usage: node examples/edited-recording.mjs <recording.json> <output.mp4>

import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import { Muxer, ArrayBufferTarget } from '../.task-build/src/index.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(here, '..');

const [, , recordingPath, outputPath] = process.argv;

if (!recordingPath || !outputPath) {
	console.error('Usage: node examples/edited-recording.mjs <recording.json> <output.mp4>');
	process.exit(1);
}

const recording = JSON.parse(fs.readFileSync(recordingPath, 'utf8'));
const editLists = JSON.parse(fs.readFileSync(path.join(repoRoot, 'fixtures', 'edit-options.json'), 'utf8'));

const video = {
	codec: recording.video.codec === 'avc' ? 'avc' : recording.video.codec,
	width: recording.video.width,
	height: recording.video.height
};
const audio = {
	codec: recording.audio.codec === 'aac' ? 'aac' : recording.audio.codec,
	sampleRate: recording.audio.sampleRate,
	numberOfChannels: recording.audio.numberOfChannels
};

const videoDecoderConfig = () => ({
	codec: 'avc1.64000a',
	codedWidth: recording.video.width,
	codedHeight: recording.video.height,
	description: Uint8Array.from(Buffer.from(recording.video.description, 'base64')).buffer
});

const audioDecoderConfig = () => ({
	codec: 'mp4a.40.2',
	sampleRate: recording.audio.sampleRate,
	numberOfChannels: recording.audio.numberOfChannels,
	description: Uint8Array.from(Buffer.from(recording.audio.description, 'base64')).buffer
});

const target = new ArrayBufferTarget();
const muxer = new Muxer({
	target,
	video,
	audio: recording.audio ? audio : undefined,
	// A non-fragmented layout keeps moov after mdat, like the fixture's baseline; edit lists do not depend on it.
	fastStart: false,
	firstTimestampBehavior: 'preserve',
	editLists
});

// Interleave both tracks in decode-timestamp order, the way a real encoder hands them over.
const events = [];
for (const [index, sample] of recording.video.samples.entries()) {
	events.push({ track: 'video', index, sample });
}
if (recording.audio) {
	for (const [index, sample] of recording.audio.samples.entries()) {
		events.push({ track: 'audio', index, sample });
	}
}
events.sort((a, b) => a.sample.dtsUs - b.sample.dtsUs);

for (const { track, index, sample } of events) {
	const data = Uint8Array.from(Buffer.from(sample.data, 'base64'));
	const meta = index === 0
		? { decoderConfig: track === 'video' ? videoDecoderConfig() : audioDecoderConfig() }
		: undefined;

	if (track === 'video') {
		muxer.addVideoChunkRaw(data, sample.type, sample.ptsUs, sample.durationUs, meta, sample.ptsUs - sample.dtsUs);
	} else {
		muxer.addAudioChunkRaw(data, sample.type, sample.ptsUs, sample.durationUs, meta);
	}
}

muxer.finalize();

fs.mkdirSync(path.dirname(outputPath), { recursive: true });
fs.writeFileSync(outputPath, Buffer.from(target.buffer));

console.log(`Wrote ${outputPath} (${(target.buffer.byteLength / 1024).toFixed(1)} KiB) with preserved edit timeline.`);
