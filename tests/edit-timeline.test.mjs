import assert from 'node:assert/strict';
import fs from 'node:fs';
import { group, check } from '../task_support/taskcheck.mjs';
import { loadRecording, configs, submit } from '../task_support/input.mjs';

const production = await import('../.task-build/src/index.js');
const { Muxer, ArrayBufferTarget, StreamTarget } = production;

const fixture = loadRecording();
const editOptions = JSON.parse(fs.readFileSync('fixtures/edit-options.json', 'utf8'));

// ---------------------------------------------------------------------------------------------
// Independent box reader. Deliberately does not reuse any production writer/bookkeeping object: it
// walks raw bytes and reconstructs sample tables, edit lists, payload addresses and movie timing.
// ---------------------------------------------------------------------------------------------

function parseBoxes(bytes, start = 0, end = bytes.length) {
	const result = [];
	let at = start;
	while (at < end) {
		assert(at + 8 <= end, 'short box header');
		let size = bytes.readUInt32BE(at);
		let header = 8;
		const type = bytes.toString('ascii', at + 4, at + 8);
		if (size === 1) {
			assert(at + 16 <= end, 'short large box header');
			size = Number(bytes.readBigUInt64BE(at + 8));
			header = 16;
		}
		if (size === 0) size = end - at;
		assert(Number.isSafeInteger(size) && size >= header && at + size <= end, 'bad box size');
		result.push({ type, start: at, data: at + header, end: at + size, size, bytes });
		at += size;
	}
	return result;
}

function children(box) {
	return parseBoxes(box.bytes, box.data, box.end);
}

function one(box, type) {
	const found = children(box).filter(x => x.type === type);
	assert.equal(found.length, 1, `missing/duplicate ${type}`);
	return found[0];
}

function maybe(box, type) {
	const found = children(box).filter(x => x.type === type);
	assert(found.length <= 1, `duplicate ${type}`);
	return found[0];
}

function readTable(box, width, reader) {
	const count = box.bytes.readUInt32BE(box.data + 4);
	assert.equal(box.data + 8 + count * width, box.end, `${box.type} table length`);
	return Array.from({ length: count }, (_, i) => reader(box.bytes, box.data + 8 + i * width));
}

function readTrack(trackBox) {
	const bytes = trackBox.bytes;
	const mdia = one(trackBox, 'mdia');
	const mdhd = one(mdia, 'mdhd');
	const stbl = one(one(mdia, 'minf'), 'stbl');
	const mdhdVersion = bytes[mdhd.data];
	const timescale = bytes.readUInt32BE(mdhd.data + 12);
	const mediaDuration = mdhdVersion
		? Number(bytes.readBigUInt64BE(mdhd.data + 24))
		: bytes.readUInt32BE(mdhd.data + 16);

	const sttsRuns = readTable(one(stbl, 'stts'), 8, (b, p) => [b.readUInt32BE(p), b.readUInt32BE(p + 4)]);
	const deltas = sttsRuns.flatMap(([count, delta]) => Array(count).fill(delta));

	const ctts = maybe(stbl, 'ctts');
	const cttsVersion = ctts ? bytes[ctts.data] : null;
	const offsets = ctts
		? readTable(ctts, 8, (b, p) => [b.readUInt32BE(p), cttsVersion === 1
			? b.readInt32BE(p + 4)
			: b.readUInt32BE(p + 4)]).flatMap(([count, value]) => Array(count).fill(value))
		: Array(deltas.length).fill(0);
	assert.equal(deltas.length, offsets.length, 'stts/ctts sample count mismatch');

	let dts = 0;
	const samples = deltas.map((duration, i) => {
		const sample = { dts, pts: dts + offsets[i], duration, offset: offsets[i] };
		dts += duration;
		return sample;
	});

	const stsz = one(stbl, 'stsz');
	const fixedSize = bytes.readUInt32BE(stsz.data + 4);
	const sampleCount = bytes.readUInt32BE(stsz.data + 8);
	const sizes = Array.from({ length: sampleCount }, (_, i) =>
		fixedSize || bytes.readUInt32BE(stsz.data + 12 + 4 * i)
	);
	assert.equal(sizes.length, samples.length, 'stsz count');

	const stco = maybe(stbl, 'stco') ?? one(stbl, 'co64');
	const locations = readTable(stco, stco.type === 'co64' ? 8 : 4, (b, p) =>
		stco.type === 'co64' ? Number(b.readBigUInt64BE(p)) : b.readUInt32BE(p)
	);
	const stscRuns = readTable(one(stbl, 'stsc'), 12, (b, p) =>
		[b.readUInt32BE(p), b.readUInt32BE(p + 4), b.readUInt32BE(p + 8)]);

	let sampleIndex = 0;
	let runIndex = 0;
	for (let chunk = 0; chunk < locations.length; chunk++) {
		while (runIndex + 1 < stscRuns.length && stscRuns[runIndex + 1][0] <= chunk + 1) runIndex++;
		let position = locations[chunk];
		for (let n = 0; n < stscRuns[runIndex][1]; n++) {
			assert(sampleIndex < samples.length, 'stsc coverage');
			assert(position + sizes[sampleIndex] <= bytes.length, 'payload past end of file');
			Object.assign(samples[sampleIndex], {
				position,
				size: sizes[sampleIndex],
				payload: bytes.subarray(position, position + sizes[sampleIndex])
			});
			position += sizes[sampleIndex];
			sampleIndex++;
		}
	}
	assert.equal(sampleIndex, samples.length, 'chunk coverage');

	const tkhd = one(trackBox, 'tkhd');
	const tkhdVersion = bytes[tkhd.data];
	const movieDuration = tkhdVersion
		? Number(bytes.readBigUInt64BE(tkhd.data + 28))
		: bytes.readUInt32BE(tkhd.data + 20);

	let edits = [];
	const edts = maybe(trackBox, 'edts');
	if (edts) {
		const elst = one(edts, 'elst');
		const version = bytes[elst.data];
		edits = readTable(elst, version ? 20 : 12, (b, p) => ({
			duration: version ? Number(b.readBigUInt64BE(p)) : b.readUInt32BE(p),
			mediaTime: version ? Number(b.readBigInt64BE(p + 8)) : b.readInt32BE(p + 4),
			rateInteger: b.readInt16BE(p + (version ? 16 : 8)),
			rateFraction: b.readInt16BE(p + (version ? 18 : 10))
		}));
		edits.version = version;
	}

	const hdlr = one(mdia, 'hdlr');
	const subtype = bytes.toString('ascii', hdlr.data + 8, hdlr.data + 12);
	const type = subtype === 'vide' ? 'video' : subtype === 'soun' ? 'audio' : subtype;

	return {
		type, timescale, mdhdVersion, mediaDuration, movieDuration, tkhdVersion,
		samples, edits, cttsVersion, editsPresent: !!edts
	};
}

function readMovie(buffer) {
	const top = parseBoxes(buffer);
	const moov = top.find(b => b.type === 'moov');
	assert(moov, 'no moov box');
	const mvhd = one(moov, 'mvhd');
	const version = buffer[mvhd.data];
	return {
		top,
		movieTimescale: buffer.readUInt32BE(mvhd.data + (version ? 20 : 12)),
		movieDuration: version
			? Number(buffer.readBigUInt64BE(mvhd.data + 24))
			: buffer.readUInt32BE(mvhd.data + 16),
		tracks: children(moov).filter(b => b.type === 'trak').map(readTrack)
	};
}

const bufferOf = target => Buffer.from(new Uint8Array(target.buffer));

function collectStreamWrites(options = {}) {
	const writes = [];
	const target = new StreamTarget({
		onData: (data, position) => writes.push({ data: data.slice(), position }),
		...options
	});
	return { target, writes };
}

function assembleWrites(writes) {
	const size = Math.max(0, ...writes.map(x => x.position + x.data.byteLength));
	const bytes = Buffer.alloc(size);
	for (const write of writes) bytes.set(write.data, write.position);
	return bytes;
}

function decoderConfigFor(track, recording) {
	if (track === 'video') {
		return {
			codec: 'avc1.64000a',
			codedWidth: recording.video.width,
			codedHeight: recording.video.height,
			description: Uint8Array.from(Buffer.from(recording.video.description, 'base64')).buffer
		};
	}
	return {
		codec: 'mp4a.40.2',
		sampleRate: recording.audio.sampleRate,
		numberOfChannels: recording.audio.numberOfChannels,
		description: Uint8Array.from(Buffer.from(recording.audio.description, 'base64')).buffer
	};
}

/** Interleaves raw chunks across both tracks in decode order. */
function feed(muxer, recording, { includeVideo = true, includeAudio = true } = {}) {
	const events = [];
	if (includeVideo) recording.video.samples.forEach((sample, index) => events.push({ track: 'video', sample, index }));
	if (includeAudio && recording.audio) {
		recording.audio.samples.forEach((sample, index) => events.push({ track: 'audio', sample, index }));
	}
	events.sort((a, b) => a.sample.dtsUs - b.sample.dtsUs);

	for (const { track, sample, index } of events) {
		const data = Uint8Array.from(Buffer.from(sample.data, 'base64'));
		const meta = index === 0 ? { decoderConfig: decoderConfigFor(track, recording) } : undefined;
		if (track === 'video') {
			muxer.addVideoChunkRaw(data, sample.type, sample.ptsUs, sample.durationUs, meta, sample.ptsUs - sample.dtsUs);
		} else {
			muxer.addAudioChunkRaw(data, sample.type, sample.ptsUs, sample.durationUs, meta);
		}
	}
}

/** Asserts every stored sample is the original byte sequence at a real address inside a single mdat. */
function checkPayloadIdentity(movie, recording, trackIndex) {
	const source = trackIndex === 0 ? recording.video : recording.audio;
	assert(source, 'missing source track');
	assert.equal(movie.tracks[trackIndex].samples.length, source.samples.length, 'sample count');
	const mdat = movie.top.filter(b => b.type === 'mdat');
	assert.equal(mdat.length, 1, 'expected one mdat');
	for (let i = 0; i < source.samples.length; i++) {
		const want = Buffer.from(source.samples[i].data, 'base64');
		const got = movie.tracks[trackIndex].samples[i];
		assert.equal(got.size, want.length, `sample ${i} size`);
		assert(got.payload.equals(want), `sample ${i} payload identity`);
		assert(got.position >= mdat[0].data && got.position + got.size <= mdat[0].end, `sample ${i} in mdat`);
	}
}

/** Builds a synthetic recording on a shared microsecond clock (decoder order input). */
function syntheticRecording({ width = 32, height = 32, frameRate = 1000, videoSamples, audioSamples }) {
	const make = (source, kind, list) => list.map((s, i) => ({
		id: `${kind}${i}`,
		ptsUs: s.pts,
		dtsUs: s.dts,
		durationUs: s.duration,
		type: s.type ?? (i === 0 ? 'key' : 'delta'),
		data: Buffer.from(source.samples[i % source.samples.length].data, 'base64').toString('base64')
	}));
	return {
		video: {
			codec: 'avc', width, height, frameRate,
			description: fixture.video.description,
			samples: make(fixture.video, 'v', videoSamples)
		},
		audio: audioSamples ? {
			codec: 'aac', sampleRate: 32000, numberOfChannels: 1,
			description: fixture.audio.description,
			samples: make(fixture.audio, 'a', audioSamples)
		} : undefined
	};
}

function targetOptions(recording, options) {
	const video = {
		codec: 'avc', width: recording.video.width, height: recording.video.height,
		...(recording.video.frameRate ? { frameRate: recording.video.frameRate } : {})
	};
	const audio = recording.audio ? {
		codec: 'aac', sampleRate: recording.audio.sampleRate,
		numberOfChannels: recording.audio.numberOfChannels
	} : undefined;
	return { video, audio, firstTimestampBehavior: 'preserve', ...options };
}

// =============================================================================================
// timeline
// =============================================================================================

await group('timeline', async () => {
	// --- Shipped fixtures: the canonical edited recording. ---
	const target = new ArrayBufferTarget();
	const muxer = new Muxer({
		target, ...configs(fixture), fastStart: false,
		firstTimestampBehavior: 'preserve', editLists: editOptions
	});
	submit(muxer, fixture);
	muxer.finalize();

	const movie = readMovie(bufferOf(target));
	check(movie.tracks.length === 2, 'both tracks written');
	check(movie.movieTimescale === 1000, 'movie timescale is 1000');
	check(movie.movieDuration === 180, 'movie duration is 180ms');

	const video = movie.tracks[0];
	const audio = movie.tracks[1];
	check(video.type === 'video' && audio.type === 'audio', 'track order and types');

	check(video.samples[0].dts === 0, 'video first stored DTS zeroed');
	check(video.samples[0].pts === 4608, 'video first stored PTS = input PTS - D0');
	check(video.samples[1].offset === 9216, 'video positive composition offset preserved');
	check(video.samples[2].offset === 2304, 'video reordered PTS preserved');

	check(video.edits.length === 4, 'video has four edit segments');
	check(video.edits[0].mediaTime === -1, 'empty edit writes media_time -1');
	check(video.edits[1].mediaTime === 9216, 'video source 80ms -> zeroed 160ms -> 9216 ticks');
	check(video.edits[2].mediaTime === 4608, 'video source 0ms -> zeroed 80ms -> 4608 ticks');
	check(video.edits[3].mediaTime === 9216, 'repeated forward reference');
	check(video.edits.reduce((a, e) => a + e.duration, 0) === 180, 'video movie duration 180ms');

	check(audio.samples[0].dts === 0, 'audio first stored DTS zeroed with its own D0');
	check(audio.samples.every((s, i) => s.dts === i * 1024), 'audio decode timeline in 32kHz ticks');
	check(audio.edits.length === 2, 'audio has two edit segments');
	check(audio.edits[1].mediaTime === 0, 'audio source 20ms equals its D0 -> zeroed media 0');
	check(audio.edits.reduce((a, e) => a + e.duration, 0) === 180, 'audio movie duration 180ms');

	checkPayloadIdentity(movie, fixture, 0);
	checkPayloadIdentity(movie, fixture, 1);
	check(video.cttsVersion === 0, 'all-nonnegative CTO keeps ctts version 0');
	check(audio.cttsVersion === null, 'audio emits no ctts');
	check(video.mediaDuration === 18432, 'video mdhd duration is zeroed decode end');

	// --- Per-track D0, B-frames, negative CTO, repeated/reversed/intra-frame edit segments. ---
	const synthetic = syntheticRecording({
		frameRate: 1000,
		videoSamples: [
			{ pts: 0, dts: -80000, duration: 40000, type: 'key' },
			{ pts: 160000, dts: -40000, duration: 40000 },
			{ pts: 120000, dts: 0, duration: 40000 },
			{ pts: 80000, dts: 40000, duration: 40000 },
			{ pts: 40000, dts: 80000, duration: 40000 }, // CTO -40000ms -> negative
			{ pts: 200000, dts: 120000, duration: 40000 }
		],
		audioSamples: [
			{ pts: 50000, dts: 50000, duration: 32000 },
			{ pts: 82000, dts: 82000, duration: 32000 },
			{ pts: 114000, dts: 114000, duration: 32000 },
			{ pts: 146000, dts: 146000, duration: 32000 },
			{ pts: 178000, dts: 178000, duration: 32000 },
			{ pts: 210000, dts: 210000, duration: 32000 }
		]
	});
	const syntheticEdits = {
		video: [
			{ durationUs: 20000, mediaTimeUs: null },
			{ durationUs: 40000, mediaTimeUs: 80000 },
			{ durationUs: 40000, mediaTimeUs: 0 },
			{ durationUs: 40000, mediaTimeUs: 120000 },
			{ durationUs: 40000, mediaTimeUs: 40000 }
		],
		audio: [
			{ durationUs: 20000, mediaTimeUs: null },
			{ durationUs: 160000, mediaTimeUs: 50000 }
		]
	};
	const synthTarget = new ArrayBufferTarget();
	const synthMuxer = new Muxer({
		target: synthTarget, ...targetOptions(synthetic, {}), fastStart: 'in-memory', editLists: syntheticEdits
	});
	feed(synthMuxer, synthetic);
	synthMuxer.finalize();
	const synthMovie = readMovie(bufferOf(synthTarget));
	const synthVideo = synthMovie.tracks[0];
	const synthAudio = synthMovie.tracks[1];

	check(synthVideo.timescale === 1000, 'video timescale follows frameRate');
	check(synthMovie.movieDuration === 180, 'synthetic movie duration 180ms');
	check(synthVideo.samples[0].dts === 0 && synthVideo.samples[0].pts === 80, 'video D0=-80ms zeroed');
	check(synthVideo.samples[4].offset === -40, 'negative composition offset survives');
	check(synthVideo.samples[4].pts < synthVideo.samples[4].dts + 40, 'B-frame displayed before decode point');
	check(synthVideo.cttsVersion === 1, 'negative CTO -> ctts version 1');
	check(synthVideo.edits[1].mediaTime === 160, 'mediaTime 80ms -> zeroed media 160ms');
	check(synthVideo.edits[2].mediaTime === 80, 'mediaTime 0ms -> zeroed media 80ms');
	check(synthVideo.edits[3].mediaTime === 200, 'mediaTime 120ms -> zeroed media 200ms');
	check(synthVideo.edits[4].mediaTime === 120, 'mediaTime 40ms -> zeroed media 120ms');

	check(synthAudio.timescale === 32000, 'audio timescale 32kHz');
	check(synthAudio.samples[0].dts === 0, 'audio zeroed at its own D0');
	check(synthAudio.edits[1].mediaTime === 0, 'audio source 50ms is its D0 -> zeroed media 0');
	check(synthAudio.edits.reduce((a, e) => a + e.duration, 0) === 180, 'audio movie duration 180ms');
	checkPayloadIdentity(synthMovie, synthetic, 0);
	checkPayloadIdentity(synthMovie, synthetic, 1);

	// --- Repeated and reversed segments sharing the exact payload bytes, no duplication. ---
	const repeatRecording = syntheticRecording({
		frameRate: 1000,
		videoSamples: [
			{ pts: 0, dts: -80000, duration: 40000, type: 'key' },
			{ pts: 120000, dts: -40000, duration: 40000 },
			{ pts: 40000, dts: 0, duration: 40000 },
			{ pts: 80000, dts: 40000, duration: 40000 },
			{ pts: 160000, dts: 80000, duration: 40000 }
		],
		audioSamples: null
	});
	const repeatTarget = new ArrayBufferTarget();
	const repeatMuxer = new Muxer({
		target: repeatTarget, ...targetOptions(repeatRecording, {}), fastStart: false,
		editLists: {
			video: [
				{ durationUs: 40000, mediaTimeUs: 160000 },
				{ durationUs: 40000, mediaTimeUs: 0 },
				{ durationUs: 40000, mediaTimeUs: 160000 },
				{ durationUs: 40000, mediaTimeUs: 0 },
				{ durationUs: 20000, mediaTimeUs: 40000 },
				{ durationUs: 20000, mediaTimeUs: null }
			]
		}
	});
	feed(repeatMuxer, repeatRecording);
	repeatMuxer.finalize();
	const repeatMovie = readMovie(bufferOf(repeatTarget));
	const repeatTrack = repeatMovie.tracks[0];
	check(repeatTrack.edits.length === 6, 'six segments including repeats');
	check(repeatTrack.edits[0].mediaTime === 240, 'forward source 160ms -> zeroed 240ms');
	check(repeatTrack.edits[1].mediaTime === 80, 'reverse source 0ms -> zeroed 80ms');
	check(repeatTrack.edits[2].mediaTime === repeatTrack.edits[0].mediaTime, 'repeated segment identical');
	check(repeatTrack.edits[3].mediaTime === repeatTrack.edits[1].mediaTime, 'repeated reverse identical');
	check(repeatTrack.edits[4].mediaTime === 120, 'intra-frame cut at source 40ms');
	check(repeatTrack.edits[5].mediaTime === -1, 'trailing empty edit');
	check(repeatTrack.movieDuration === 200, 'movie duration sums every segment');
	checkPayloadIdentity(repeatMovie, repeatRecording, 0);
	check(repeatTrack.samples.length === repeatRecording.video.samples.length, 'no duplicated mdat samples');
});

// =============================================================================================
// layout
// =============================================================================================

await group('layout', async () => {
	// fastStart=false: mdat then moov.
	{
		const target = new ArrayBufferTarget();
		const muxer = new Muxer({
			target, ...configs(fixture), fastStart: false,
			firstTimestampBehavior: 'preserve', editLists: editOptions
		});
		submit(muxer, fixture);
		muxer.finalize();
		const movie = readMovie(bufferOf(target));
		const types = movie.top.map(b => b.type);
		check(types.at(-1) === 'moov', 'fastStart=false puts moov after mdat');
		check(types.filter(t => t === 'mdat').length === 1, 'exactly one mdat');
		check(movie.tracks[0].editsPresent && movie.tracks[1].editsPresent, 'both traks carry edts');
		checkPayloadIdentity(movie, fixture, 0);
		checkPayloadIdentity(movie, fixture, 1);
	}

	// in-memory: moov before mdat, real offsets.
	{
		const target = new ArrayBufferTarget();
		const muxer = new Muxer({
			target, ...configs(fixture), fastStart: 'in-memory',
			firstTimestampBehavior: 'preserve', editLists: editOptions
		});
		submit(muxer, fixture);
		muxer.finalize();
		const movie = readMovie(bufferOf(target));
		check(movie.top[0].type === 'ftyp', 'ftyp is first');
		check(movie.top.findIndex(b => b.type === 'moov') === 1, 'in-memory puts moov before mdat');
		const mdat = movie.top.find(b => b.type === 'mdat');
		check(mdat.start > movie.top[0].end, 'in-memory mdat after moov');
		for (const track of movie.tracks) {
			for (const s of track.samples) {
				check(s.position >= mdat.data && s.position + s.size <= mdat.end, 'in-memory offsets inside mdat');
			}
		}
		checkPayloadIdentity(movie, fixture, 0);
		checkPayloadIdentity(movie, fixture, 1);
	}

	// Object fastStart with expected chunk counts: actual moov (with edts) must fit the reservation.
	{
		const target = new ArrayBufferTarget();
		const muxer = new Muxer({
			target, ...configs(fixture),
			fastStart: { expectedVideoChunks: 6, expectedAudioChunks: 6 },
			firstTimestampBehavior: 'preserve', editLists: editOptions
		});
		submit(muxer, fixture);
		muxer.finalize();
		const movie = readMovie(bufferOf(target));
		const moov = movie.top.find(b => b.type === 'moov');
		const mdat = movie.top.find(b => b.type === 'mdat');
		check(moov.start < mdat.start, 'reserved moov precedes mdat');
		check(moov.end <= mdat.start, 'moov never covers mdat');
		check(movie.top.some(b => b.type === 'free'), 'free box fills unused reservation');
		for (const track of movie.tracks) {
			for (const s of track.samples) {
				check(s.position >= mdat.data && s.position + s.size <= mdat.end, 'chunk points at real mdat bytes');
			}
		}
		checkPayloadIdentity(movie, fixture, 0);
		checkPayloadIdentity(movie, fixture, 1);
	}

	// StreamTarget by position, reassembled byte-for-byte.
	{
		const { target, writes } = collectStreamWrites();
		const muxer = new Muxer({
			target, ...configs(fixture), fastStart: 'in-memory',
			firstTimestampBehavior: 'preserve', editLists: editOptions
		});
		submit(muxer, fixture);
		muxer.finalize();
		check(writes.length > 0, 'stream target received writes');
		for (const write of writes) {
			check(write.position >= 0, 'stream write has a non-negative position');
		}
		const bytes = assembleWrites(writes);
		const movie = readMovie(bytes);
		check(movie.tracks.length === 2, 'stream reassembled both tracks');
		checkPayloadIdentity(movie, fixture, 0);
		checkPayloadIdentity(movie, fixture, 1);
	}

	// Chunked StreamTarget (multiple chunk-sized write callbacks) still reassembles correctly.
	{
		const { target, writes } = collectStreamWrites({ chunked: true, chunkSize: 1024 });
		const muxer = new Muxer({
			target, ...configs(fixture), fastStart: false,
			firstTimestampBehavior: 'preserve', editLists: editOptions
		});
		submit(muxer, fixture);
		muxer.finalize();
		check(writes.length > 1, 'chunked stream issued multiple writes');
		const bytes = assembleWrites(writes);
		const movie = readMovie(bytes);
		checkPayloadIdentity(movie, fixture, 0);
		checkPayloadIdentity(movie, fixture, 1);
	}

	// More than 4 kB of edit list (600 segments) with the object fastStart reservation.
	{
		const edits = [];
		for (let i = 0; i < 600; i++) edits.push({ durationUs: 1000, mediaTimeUs: i % 2 ? 40000 : 0 });
		const target = new ArrayBufferTarget();
		const muxer = new Muxer({
			target, video: { codec: 'avc', width: 16, height: 16 },
			fastStart: { expectedVideoChunks: 2 },
			firstTimestampBehavior: 'preserve', editLists: { video: edits }
		});
		const data = Uint8Array.from(Buffer.from(fixture.video.samples[0].data, 'base64'));
		muxer.addVideoChunkRaw(data, 'key', 0, 40000, { decoderConfig: decoderConfigFor('video', fixture) }, 0);
		muxer.addVideoChunkRaw(data, 'delta', 40000, 40000, undefined, 0);
		muxer.finalize();
		const movie = readMovie(bufferOf(target));
		check(movie.tracks[0].edits.length === 600, 'all 600 segments serialized');
		check(movie.tracks[0].movieDuration === 600, 'movie duration equals segment sum');
		const moov = movie.top.find(b => b.type === 'moov');
		const mdat = movie.top.find(b => b.type === 'mdat');
		check(moov.size > 4096, 'moov is larger than a 4 kB allowance');
		check(moov.start < mdat.start && moov.end <= mdat.start, 'large moov does not overwrite mdat');
		for (const s of movie.tracks[0].samples) {
			check(s.position >= mdat.data && s.position + s.size <= mdat.end, 'payload addresses valid');
		}
	}

	// elst version 1 when media_time does not fit 32 bits (large media timescale).
	{
		const target = new ArrayBufferTarget();
		const muxer = new Muxer({
			target, video: { codec: 'avc', width: 16, height: 16, frameRate: 2147483647 },
			fastStart: false, firstTimestampBehavior: 'preserve',
			editLists: { video: [{ durationUs: 1000000, mediaTimeUs: 2000000 }, { durationUs: 1000000, mediaTimeUs: null }] }
		});
		const data = new Uint8Array([9, 9, 9]);
		muxer.addVideoChunkRaw(data, 'key', 0, 1000000, { decoderConfig: decoderConfigFor('video', fixture) }, 0);
		muxer.addVideoChunkRaw(data, 'delta', 2000000, 1000000, undefined, 1000000);
		muxer.finalize();
		const movie = readMovie(bufferOf(target));
		check(movie.tracks[0].edits.version === 1, 'elst uses version 1');
		check(movie.tracks[0].edits[0].mediaTime === 4294967294, 'elst v1 media_time is 64-bit');
		check(movie.tracks[0].mdhdVersion === 1, 'mdhd uses version 1 for the large duration');
		check(movie.tracks[0].edits[0].rateInteger === 1 && movie.tracks[0].edits[0].rateFraction === 0, 'rate is 1');
		check(movie.movieTimescale === 1000, 'movie timescale stays 1000');
		check(movie.movieDuration === 2000, 'movie duration is the two segments in ms');
	}
});

// =============================================================================================
// validation
// =============================================================================================

await group('validation', async () => {
	const expectConstructorError = (options, pattern, label) => {
		const writes = [];
		const target = new StreamTarget({ onData: (data, position) => writes.push(position) });
		let threw = false;
		try {
			new Muxer({ target, ...options });
		} catch (error) {
			threw = true;
			check(pattern.test(error.message), `${label}: message`);
		}
		check(threw, `${label}: throws`);
		check(writes.length === 0, `${label}: no StreamTarget callback before throw`);
	};

	expectConstructorError(
		{ video: { codec: 'avc', width: 16, height: 16 }, fastStart: 'fragmented', firstTimestampBehavior: 'preserve', editLists: editOptions },
		/fragmented/i, 'fragmented + editLists'
	);
	expectConstructorError(
		{ video: { codec: 'avc', width: 16, height: 16 }, fastStart: false, editLists: editOptions },
		/'preserve'/i, 'editLists without preserve'
	);
	expectConstructorError(
		{ video: { codec: 'avc', width: 16, height: 16 }, fastStart: false, firstTimestampBehavior: 'preserve', editLists: { audio: editOptions.audio } },
		/no audio/i, 'editLists for unconfigured audio'
	);
	expectConstructorError(
		{ video: { codec: 'avc', width: 16, height: 16 }, fastStart: false, firstTimestampBehavior: 'preserve', editLists: { video: [] } },
		/at least one|non-empty/i, 'empty configured track list'
	);
	expectConstructorError(
		{ video: { codec: 'avc', width: 16, height: 16 }, fastStart: false, firstTimestampBehavior: 'preserve', editLists: { video: [{ durationUs: 1500, mediaTimeUs: null }] } },
		/multiple of 1000/i, 'duration not divisible by 1000'
	);
	expectConstructorError(
		{ video: { codec: 'avc', width: 16, height: 16 }, fastStart: false, firstTimestampBehavior: 'preserve', editLists: { video: [{ durationUs: 0, mediaTimeUs: null }] } },
		/positive/i, 'zero duration'
	);
	expectConstructorError(
		{ video: { codec: 'avc', width: 16, height: 16 }, fastStart: false, firstTimestampBehavior: 'preserve', editLists: { video: [{ durationUs: 1000, mediaTimeUs: -5 }] } },
		/non-negative/i, 'negative media time'
	);
	expectConstructorError(
		{ video: { codec: 'avc', width: 16, height: 16 }, fastStart: false, firstTimestampBehavior: 'preserve', editLists: { video: [{ durationUs: 1000, mediaTimeUs: 1500 }] } },
		/does not land exactly/i, 'media time off the media tick'
	);
	expectConstructorError(
		{ video: { codec: 'avc', width: 16, height: 16 }, fastStart: false, firstTimestampBehavior: 'preserve', editLists: { video: [{ durationUs: 1000, mediaTimeUs: 2000000000.5 }] } },
		/non-negative safe integer/i, 'non-integer media time'
	);
	expectConstructorError(
		{ video: { codec: 'avc', width: 16, height: 16 }, fastStart: false, firstTimestampBehavior: 'preserve', editLists: { video: [{ durationUs: 1000, mediaTimeUs: null }, { durationUs: 9007199254741000, mediaTimeUs: null }] } },
		/safe integer|multiple of 1000/i, 'unsafe duration'
	);
	// (The rejected cases above all avoided touching the target before throwing.)



	// Invalid add leaves state untouched; a corrected submission continues.
	{
		const target = new ArrayBufferTarget();
		const muxer = new Muxer({
			target, video: { codec: 'avc', width: 16, height: 16 }, fastStart: false,
			firstTimestampBehavior: 'preserve', editLists: { video: [{ durationUs: 80000, mediaTimeUs: 0 }] }
		});
		const data = Uint8Array.from(Buffer.from(fixture.video.samples[0].data, 'base64'));
		muxer.addVideoChunkRaw(data, 'key', 0, 40000, { decoderConfig: decoderConfigFor('video', fixture) }, 0);

		assert.throws(() => muxer.addVideoChunkRaw(data, 'delta', 40000, 0), /positive safe integer/i);
		assert.throws(() => muxer.addVideoChunkRaw(data, 'delta', 40001, 40000), /does not land exactly/i);
		assert.throws(() => muxer.addVideoChunkRaw(data, 'delta', 80000, 40000), /contiguous/i);
		muxer.addVideoChunkRaw(data, 'delta', 40000, 40000, undefined, 0);
		muxer.finalize();
		const movie = readMovie(bufferOf(target));
		check(movie.tracks[0].samples.length === 2, 'only accepted samples counted');
		check(movie.tracks[0].samples[1].dts === 2304, 'DTS timeline intact after rejects');
	}

	// finalize fails before writing when the edit list is not covered; retry succeeds after filling the gap.
	{
		const writes = [];
		const target = new StreamTarget({
			onData: (data, position) => writes.push({ data: data.slice(), position }),
			chunked: true, chunkSize: 4096
		});
		const muxer = new Muxer({
			target, video: { codec: 'avc', width: 16, height: 16 }, fastStart: false,
			firstTimestampBehavior: 'preserve', editLists: { video: [{ durationUs: 80000, mediaTimeUs: 0 }] }
		});
		const data = Uint8Array.from(Buffer.from(fixture.video.samples[0].data, 'base64'));
		muxer.addVideoChunkRaw(data, 'key', 0, 40000, { decoderConfig: decoderConfigFor('video', fixture) }, 0);
		const before = writes.length;
		assert.throws(() => muxer.finalize(), /not covered/i);
		check(writes.length === before, 'failed finalize appended nothing to the target');
		muxer.addVideoChunkRaw(data, 'delta', 40000, 40000, undefined, 0);
		muxer.finalize();
		check(writes.length > before, 'retried finalize flushed the file');
		const movie = readMovie(assembleWrites(writes));
		check(movie.tracks[0].samples.length === 2, 'retried file contains both samples');
		check(movie.tracks[0].editsPresent, 'retried file contains the edit list');
	}

	// Values are frozen at construction; external mutation cannot affect the written file.
	{
		const edits = structuredClone(editOptions);
		const target = new ArrayBufferTarget();
		const muxer = new Muxer({ target, ...configs(fixture), fastStart: false, firstTimestampBehavior: 'preserve', editLists: edits });
		edits.video[0].durationUs = 9999999;
		edits.video[1].mediaTimeUs = 999999999;
		edits.video.length = 1;
		edits.audio.length = 0;
		submit(muxer, fixture);
		muxer.finalize();
		const movie = readMovie(bufferOf(target));
		check(movie.tracks[0].edits.length === 4, 'video edit count frozen');
		check(movie.tracks[1].edits.length === 2, 'audio edit count frozen');
		check(movie.tracks[0].edits[0].duration === 20, 'frozen edit duration');
		check(movie.tracks[0].edits[1].mediaTime === 9216, 'frozen edit media time');
	}

	// Unsafe / non-integral timestamp inputs are rejected.
	{
		const muxer = new Muxer({
			target: new ArrayBufferTarget(), video: { codec: 'avc', width: 16, height: 16 }, fastStart: false,
			firstTimestampBehavior: 'preserve', editLists: { video: [{ durationUs: 80000, mediaTimeUs: 0 }] }
		});
		const data = new Uint8Array([1, 2, 3]);
		assert.throws(() => muxer.addVideoChunkRaw(data, 'key', Number.MAX_SAFE_INTEGER, 40000), /safe integer|does not land exactly/i);
		assert.throws(() => muxer.addVideoChunkRaw(data, 'key', 0.5, 40000), /safe integer/i);
		assert.throws(() => muxer.addVideoChunkRaw(data, 'key', 0, 40000.5), /safe integer/i);
		assert.throws(() => muxer.addVideoChunkRaw(data, 'key', 1000, 40000), /does not land exactly/i);
		check(true, 'unsafe timestamp inputs rejected');
	}

	// Repeated finalize and add-after-finalize keep the existing rejection.
	{
		const target = new ArrayBufferTarget();
		const muxer = new Muxer({
			target, video: { codec: 'avc', width: 16, height: 16 }, fastStart: false,
			firstTimestampBehavior: 'preserve', editLists: { video: [{ durationUs: 40000, mediaTimeUs: 0 }] }
		});
		const data = new Uint8Array([1, 2, 3]);
		muxer.addVideoChunkRaw(data, 'key', 0, 40000, { decoderConfig: decoderConfigFor('video', fixture) }, 0);
		muxer.finalize();
		assert.throws(() => muxer.finalize(), /more than once/i);
		assert.throws(() => muxer.addVideoChunkRaw(data, 'delta', 40000, 40000), /after the file has been finalized/i);
		check(true, 'finalize/add rejections preserved');
	}
});

// =============================================================================================
// compat
// =============================================================================================

await group('compat', async () => {
	// Existing 'offset' output is unchanged: no edit lists, moov after mdat.
	{
		const target = new ArrayBufferTarget();
		const muxer = new Muxer({ target, ...configs(fixture), fastStart: false, firstTimestampBehavior: 'offset' });
		submit(muxer, fixture);
		muxer.finalize();
		const movie = readMovie(bufferOf(target));
		check(movie.tracks[0].editsPresent === false && movie.tracks[1].editsPresent === false, 'offset emits no edts');
		check(movie.top.at(-1).type === 'moov', 'offset moov follows mdat');
		check(movie.tracks[0].samples[0].dts === 0, 'offset zeroes the shared earliest DTS');
		checkPayloadIdentity(movie, fixture, 0);
		checkPayloadIdentity(movie, fixture, 1);
	}

	// Existing 'strict' behavior rejects a non-zero first DTS.
	{
		const target = new ArrayBufferTarget();
		const muxer = new Muxer({ target, video: { codec: 'avc', width: 16, height: 16 }, fastStart: 'in-memory' });
		const first = fixture.video.samples[0];
		assert.throws(
			() => muxer.addVideoChunkRaw(
				Uint8Array.from(Buffer.from(first.data, 'base64')), first.type, first.ptsUs, first.durationUs,
				{ decoderConfig: decoderConfigFor('video', fixture) }, first.ptsUs - first.dtsUs
			),
			/timestamp of 0/i
		);
		check(true, 'strict rejects non-zero first DTS');
	}

	// 'cross-track-offset' still aligns both tracks to the earlier first timestamp.
	{
		const target = new ArrayBufferTarget();
		const muxer = new Muxer({ target, ...configs(fixture), fastStart: 'in-memory', firstTimestampBehavior: 'cross-track-offset' });
		submit(muxer, fixture);
		muxer.finalize();
		const movie = readMovie(bufferOf(target));
		check(movie.tracks[0].samples[0].dts === 0, 'video aligned to shared base');
		check(movie.tracks[1].samples[0].dts >= 0, 'audio non-negative after shared base offset');
		check(movie.tracks[0].editsPresent === false, 'cross-track-offset emits no edts');
	}

	// Option validation for the legacy options is preserved.
	{
		assert.throws(
			() => new Muxer({ target: new ArrayBufferTarget(), video: { codec: 'avc', width: 16, height: 16 }, fastStart: 'nope' }),
			/'fastStart' option must be/i
		);
		assert.throws(
			() => new Muxer({ target: new ArrayBufferTarget(), video: { codec: 'avc', width: 16, height: 16 }, fastStart: false, firstTimestampBehavior: 'bogus' }),
			/Invalid first timestamp behavior/i
		);
		check(true, 'legacy option validation intact');
	}

	// preserve without editLists zeroes each track's own D0 and emits no edts.
	{
		const target = new ArrayBufferTarget();
		const muxer = new Muxer({ target, ...configs(fixture), fastStart: false, firstTimestampBehavior: 'preserve' });
		submit(muxer, fixture);
		muxer.finalize();
		const movie = readMovie(bufferOf(target));
		check(movie.tracks[0].editsPresent === false, 'preserve without editLists has no edts');
		check(movie.tracks[0].samples[0].dts === 0 && movie.tracks[1].samples[0].dts === 0, 'each track zeroed at its own D0');
		check(movie.tracks[1].samples[0].pts === 0, 'audio PTS also zeroed at its own D0');
		checkPayloadIdentity(movie, fixture, 0);
		checkPayloadIdentity(movie, fixture, 1);
	}

	// preserve output is identical for the same input regardless of which layout wraps it.
	{
		const a = new ArrayBufferTarget();
		const muxA = new Muxer({ target: a, ...configs(fixture), fastStart: false, firstTimestampBehavior: 'preserve', editLists: editOptions });
		submit(muxA, fixture);
		muxA.finalize();
		const b = new ArrayBufferTarget();
		const muxB = new Muxer({ target: b, ...configs(fixture), fastStart: 'in-memory', firstTimestampBehavior: 'preserve', editLists: editOptions });
		submit(muxB, fixture);
		muxB.finalize();
		const movieA = readMovie(bufferOf(a));
		const movieB = readMovie(bufferOf(b));
		check(movieA.movieDuration === movieB.movieDuration, 'same movie duration across layouts');
		check(movieA.tracks[0].samples[0].dts === movieB.tracks[0].samples[0].dts, 'same zeroed DTS across layouts');
		check(movieA.tracks[0].edits[1].mediaTime === movieB.tracks[0].edits[1].mediaTime, 'same media times across layouts');
		check(movieA.tracks[0].mediaDuration === movieB.tracks[0].mediaDuration, 'same media duration across layouts');
	}
});
