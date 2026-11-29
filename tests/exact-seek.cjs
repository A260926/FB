'use strict';

// Tests for Player.seekExact(). Everything here runs against the real TS
// demuxer, the production video/audio decoders, the real Player and the real
// WebAudio output. Only the clock, the network source, the canvas and the
// AudioContext are substituted (see task_support/environment.cjs).

const assert = require('node:assert/strict');
const setup = require('../task_support/environment.cjs');

// A shared module for decoder classes only; players are always created fresh.
const J = setup({audio: false}).J;

function makePlayer(opts, stream, chunk) {
	const env = setup(opts || {});
	const player = env.create(opts || {});
	env.feed(player, stream.ts, chunk || 7);
	return {env, player};
}
const { picture, audio: audioFrame } = require('../task_support/exact-fixture.cjs');
const { packets } = require('../task_support/transport-fixture.cjs');

const FRAME_RATE = 25;
const SAMPLE_RATE = 48000;
const FRAME_SAMPLES = 1152;

// Build a synthetic TS stream with multiple distinguishable I/P GOPs, non-zero
// MP2 audio, multi-picture PES packets and unequal audio/video frame lengths.
function buildStream(opts) {
	opts = opts || {};
	const startPts = opts.startPts !== undefined ? opts.startPts : 0;
	const vFrames = opts.vFrames || 24;
	const aFrames = opts.aFrames || 40;
	const vPerPes = opts.vPerPes || 3;
	const aPerPes = opts.aPerPes || 5;

	const video = [];
	for (let i = 0; i < vFrames; i++) {
		// The synthetic fixture encodes the GOP index as a small DC delta;
		// cycle eight distinguishable GOPs so longer streams stay valid.
		const gop = Math.floor(i / 6) % 8;
		video.push(picture(i % 6 + gop * 6));
	}
	video[vFrames - 1] = Buffer.concat([
		video[vFrames - 1], Buffer.from([0, 0, 1, 0xb7])
	]);

	const sound = [];
	for (let i = 0; i < aFrames; i++) {
		sound.push(audioFrame(i));
	}

	const events = [];
	for (let i = 0; i < video.length; i += vPerPes) {
		events.push({
			t: startPts + i / FRAME_RATE,
			pid: 256,
			id: 0xe0,
			data: Buffer.concat(video.slice(i, i + vPerPes))
		});
	}
	for (let i = 0; i < sound.length; i += aPerPes) {
		events.push({
			t: startPts + i * FRAME_SAMPLES / SAMPLE_RATE,
			pid: 257,
			id: 0xc0,
			data: Buffer.concat(sound.slice(i, i + aPerPes))
		});
	}
	events.sort((a, b) => a.t - b.t || a.id - b.id);

	const cc = {256: 0, 257: 0};
	const ts = Buffer.concat(events.map(ev => {
		const p = packets(ev.pid, ev.id, Math.round(ev.t * 90000), ev.data, cc[ev.pid]);
		cc[ev.pid] += p.length / 188;
		return p;
	}));

	return {
		ts,
		video: Buffer.concat(video),
		audio: Buffer.concat(sound),
		startPts,
		duration: Math.min(vFrames / FRAME_RATE, aFrames * FRAME_SAMPLES / SAMPLE_RATE)
	};
}

function referenceVideo(stream, startPts) {
	const decoder = new J.Decoder.MPEG1Video({decodeFirstFrame: false});
	const frames = [];
	decoder.connect({
		resize() {},
		render(y, cr, cb) {
			frames.push({
				y: Uint8Array.from(y),
				cr: Uint8Array.from(cr),
				cb: Uint8Array.from(cb)
			});
		}
	});
	decoder.write(startPts, stream.video);
	while (decoder.decode()) {}
	return frames;
}

function referenceAudio(stream, startPts) {
	const decoder = new J.Decoder.MP2Audio({streaming: false});
	const left = [], right = [];
	decoder.connect({
		enqueuedTime: 0,
		play(rate, l, r) {
			for (let i = 0; i < l.length; i++) {
				left.push(l[i]);
				right.push(r[i]);
			}
		}
	});
	decoder.write(startPts, stream.audio);
	while (decoder.decode()) {}
	return {left, right};
}

function sameFrame(a, b) {
	return a && b &&
		a.y.length === b.y.length &&
		a.y.every((v, i) => v === b.y[i]) &&
		a.cr.every((v, i) => v === b.cr[i]) &&
		a.cb.every((v, i) => v === b.cb[i]);
}

function maxError(got, want, start, count) {
	let max = 0;
	for (let i = 0; i < count; i++) {
		max = Math.max(max, Math.abs(got[start + i] - want[i]));
	}
	return max;
}

function wrapCounter(obj, method) {
	const owned = obj[method].bind(obj);
	const counter = {count: 0};
	obj[method] = function() {
		counter.count++;
		return owned.apply(null, arguments);
	};
	return counter;
}

const cases = [];

function add(group, name, run) {
	cases.push({group, name, run});
}


// ---------------------------------------------------------------------------
// index
// ---------------------------------------------------------------------------

add('index', 'index-built-on-first-seek-only', (check) => {
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: true}, stream);

	const video = player.video;
	const audio = player.audio;

	check(video.compressedIndex == null, 'video index must not exist before the first seek');
	check(audio.compressedIndex == null, 'audio index must not exist before the first seek');

	const decodedPictures = wrapCounter(video, 'decodePicture');
	const decodedAudio = wrapCounter(audio, 'decodeFrame');

	check(player.seekExact(0.2) === true, 'first exact seek must succeed');

	check(video.compressedIndex != null, 'video index must be built by the first seek');
	check(audio.compressedIndex != null, 'audio index must be built by the first seek');

	// Index construction alone must never decode anything.
	check(decodedPictures.count <= 6, 'video seek must only decode the current GOP (' + decodedPictures.count + ')');
	check(decodedAudio.count <= 3, 'audio seek must only decode three frames (' + decodedAudio.count + ')');

	const videoIndex = video.compressedIndex;
	const audioIndex = audio.compressedIndex;
	const pictures = videoIndex.items.filter(i => i.type).length;
	check(pictures === 24, 'index must contain every video picture (' + pictures + ')');

	const frames = audioIndex.frames.length;
	check(frames === 40, 'audio index must contain every MP2 frame (' + frames + ')');

	// A second seek reuses the index instead of rebuilding it.
	player.seekExact(0.6);
	check(video.compressedIndex === videoIndex, 'second seek must reuse the video index');
	check(audio.compressedIndex === audioIndex, 'second seek must reuse the audio index');
});

add('index', 'index-does-not-cache-pcm-or-pictures', (check) => {
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: true}, stream);

	const video = player.video;
	const audio = player.audio;

	// Decoder workspaces have a fixed size regardless of stream duration.
	const vY = video.currentY.length;
	const aSuffix = audio._suffixLeft.length;

	check(player.seekExact(0.1) === true, 'first seek');
	check(player.seekExact(0.7) === true, 'second seek');

	check(video.currentY.length === vY, 'video picture workspace must stay fixed');
	check(video.forwardY.length === vY, 'video forward workspace must stay fixed');
	check(audio.left.length === 1152 && audio.right.length === 1152,
		'audio frame workspace must stay fixed');
	check(audio._suffixLeft.length === aSuffix, 'audio suffix workspace must stay fixed');

	// No whole-stream PCM buffer may have been retained.
	check(!audio.fullPCM && !audio.pcmCache, 'audio must not cache the whole PCM stream');

	// The index is metadata only; scanning it again finds no PCM buffers.
	const index = audio.compressedIndex;
	check(index.frames.every(f => !f.pcm && !f.samples),
		'audio index entries must not carry PCM');
});

add('index', 'multi-frame-pes-boundaries', (check) => {
	const stream = buildStream({vPerPes: 3, aPerPes: 5});
	const {env, player} = makePlayer({audio: true}, stream);

	const video = player.video;
	check(player.seekExact(0.4) === true, 'seek must accept a multi-picture PES stream');

	const items = video.compressedIndex.items.filter(i => i.type);
	check(items.length === 24, 'all pictures indexed across PES packets');
	// Positions are contiguous even though a PES carries three pictures with a
	// single PTS.
	const positions = video.compressedIndex.positions.filter(p => p !== null);
	for (let i = 0; i < positions.length; i++) {
		check(positions[i] === i, 'picture positions must be contiguous');
	}
	check(Math.abs(video.getExactDuration() - 24 / FRAME_RATE) < 1e-9,
		'video duration derives from contiguous picture positions');
});

add('index', 'rejects-unsupported-input', (check) => {
	// Not loaded yet.
	const envNotLoaded = setup({audio: true});
	check(envNotLoaded.create().seekExact(0.1) === false, 'unloaded player must reject');

	const stream = buildStream({});
	const {env, player} = makePlayer({audio: true}, stream);

	// Invalid times.
	check(player.seekExact(-1) === false, 'negative time rejected');
	check(player.seekExact(NaN) === false, 'NaN rejected');
	check(player.seekExact(Infinity) === false, 'Infinity rejected');
	check(player.seekExact('0.1') === false, 'non-number rejected');
	check(player.seekExact(undefined) === false, 'undefined rejected');

	// Out of range.
	check(player.seekExact(stream.duration) === false, 'duration is exclusive');
	check(player.seekExact(stream.duration + 1) === false, 'beyond duration rejected');
	check(player.seekExact(1000) === false, 'far beyond duration rejected');

	// Streaming sources are unsupported even when complete.
	const streaming = makePlayer({audio: true}, stream);
	streaming.player.options.streaming = true;
	check(streaming.player.seekExact(0.1) === false, 'streaming source must reject');

	// WebAssembly decoders are not part of the supported path.
	// Simulate a WebAssembly decoder by replacing the decoder classes.
	const wasmEnv = setup({audio: true});
	const wasmPlayer = wasmEnv.create({audio: true});
	wasmEnv.feed(wasmPlayer, stream.ts, 7);
	wasmPlayer.options.wasmModule = {};
	check(wasmPlayer.seekExact(0.1) === false, 'wasm path must reject');
});

add('index', 'rejection-does-not-move-state', (check) => {
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: true}, stream);

	const video = player.video;
	const audio = player.audio;

	check(player.seekExact(0.3) === true, 'baseline seek');
	const snapshot = {
		vbits: video.bits.index,
		abits: audio.bits.index,
		vtime: video.currentTime,
		atime: audio.currentTime,
		renders: env.rendered.length,
		nodes: env.nodes.length,
		ct: player.currentTime,
		paused: player.paused,
		wants: player.wantsToPlay
	};

	for (const bad of [-1, NaN, stream.duration + 1, 1000]) {
		check(player.seekExact(bad) === false, 'seek ' + bad + ' must be rejected');
	}

	check(video.bits.index === snapshot.vbits, 'video cursor unchanged after rejection');
	check(audio.bits.index === snapshot.abits, 'audio cursor unchanged after rejection');
	check(video.currentTime === snapshot.vtime, 'video clock unchanged after rejection');
	check(audio.currentTime === snapshot.atime, 'audio clock unchanged after rejection');
	check(env.rendered.length === snapshot.renders, 'picture unchanged after rejection');
	check(env.nodes.length === snapshot.nodes, 'queued audio unchanged after rejection');
	check(player.currentTime === snapshot.ct, 'player clock unchanged after rejection');
	check(player.paused === snapshot.paused, 'paused unchanged after rejection');
	check(player.wantsToPlay === snapshot.wants, 'wantsToPlay unchanged after rejection');
});


// ---------------------------------------------------------------------------
// preroll
// ---------------------------------------------------------------------------

add('preroll', 'video-frame-interior', (check) => {
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: false}, stream);
	const reference = referenceVideo(stream, stream.startPts);

	// 0.317s falls inside picture 7 (7.925 * 1/25).
	const target = 0.317;
	const targetPicture = Math.floor(target * FRAME_RATE + 1e-9);
	const before = env.rendered.length;

	let userCallbacks = 0;
	player.options.onVideoDecode = () => { userCallbacks++; };

	check(player.seekExact(target) === true, 'seek must succeed');

	check(env.rendered.length === before + 1, 'exactly the target picture is presented');
	const shown = env.rendered[env.rendered.length - 1];
	check(sameFrame(shown, reference[targetPicture]),
		'target picture must match continuous decoding');
	check(userCallbacks === 0, 'preroll must not invoke the user decode callback');

	// Rewind-then-reconstruct: at most the pictures of the target GOP are
	// decoded, never the whole stream from the beginning.
	let decoded = 0;
	const original = player.video.decodePicture.bind(player.video);
	player.video.decodePicture = function() {
		decoded++;
		return original();
	};
	check(player.seekExact(0.83) === true, 'second seek');
	// target picture 20 -> I frame 18, three pictures total
	check(decoded <= 6, 'a seek decodes at most one GOP (' + decoded + ')');
	check(decoded < 21, 'a seek must not replay the stream from the beginning');
});

add('preroll', 'video-gop-boundary', (check) => {
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: false}, stream);
	const reference = referenceVideo(stream, stream.startPts);

	// Exactly on the I frame at 0.24s (picture 6).
	let decoded = 0;
	const original = player.video.decodePicture.bind(player.video);
	player.video.decodePicture = function() {
		decoded++;
		return original();
	};

	check(player.seekExact(6 / FRAME_RATE) === true, 'GOP boundary seek');
	check(env.rendered.length === 1, 'only the I picture is presented');
	check(sameFrame(env.rendered[0], reference[6]), 'I picture pixels match');
	check(decoded === 1, 'GOP boundary requires no preroll (' + decoded + ')');

	// And at the picture right after a boundary; only the new I picture is
	// decoded, not the previous GOP.
	decoded = 0;
	check(player.seekExact(7 / FRAME_RATE) === true, 'post-boundary seek');
	check(decoded === 2, 'first P after I decodes I and P (' + decoded + ')');
});

add('preroll', 'video-continues-after-target', (check) => {
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: false}, stream);
	const reference = referenceVideo(stream, stream.startPts);

	const target = 0.317;
	const targetPicture = Math.floor(target * FRAME_RATE + 1e-9);
	check(player.seekExact(target) === true, 'seek');

	// The picture following the target is decoded next, in order.
	for (let i = 1; i <= 4; i++) {
		check(player.video.decode() === true, 'decode after target');
		const shown = env.rendered[env.rendered.length - 1];
		check(sameFrame(shown, reference[targetPicture + i]),
			'continuation picture ' + (targetPicture + i) + ' matches continuous decoding');
	}
	// The picture was not shown twice.
	check(env.rendered.length === 5, 'target shown once, then the next four pictures');
});

add('preroll', 'audio-frame-suffix', (check) => {
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: true}, stream);
	const reference = referenceAudio(stream, stream.startPts);

	const target = 0.317;
	const startSample = Math.ceil(target * SAMPLE_RATE);
	check(player.seekExact(target) === true, 'seek');

	// Next normal decode emits the remainder of the cut frame only.
	const captured = [];
	const out = player.audioOut;
	const originalPlay = out.play.bind(out);
	out.play = (rate, l, r) => {
		captured.push({rate, left: Float32Array.from(l), right: Float32Array.from(r)});
		return originalPlay(rate, l, r);
	};

	check(player.audio.decode() === true, 'first decode after seek emits the suffix');
	check(captured.length === 1, 'exactly one audio block scheduled');
	check(captured[0].rate === SAMPLE_RATE, 'sample rate preserved');
	const firstLen = captured[0].left.length;
	const frameOffset = startSample % FRAME_SAMPLES;
	check(firstLen === FRAME_SAMPLES - frameOffset,
		'suffix must be the rest of the cut frame (' + firstLen + ')');
	check(maxError(captured[0].left, reference.left.slice(startSample), 0, firstLen) <= 1e-6,
		'left suffix matches continuous decoding');
	check(maxError(captured[0].right, reference.right.slice(startSample), 0, firstLen) <= 1e-6,
		'right suffix matches continuous decoding');

	// Continue decoding; the concatenation stays sample-exact.
	for (let i = 0; i < 3; i++) {
		check(player.audio.decode() === true, 'decode continues');
	}
	let joinedL = [], joinedR = [];
	for (const block of captured) {
		joinedL = joinedL.concat(Array.from(block.left));
		joinedR = joinedR.concat(Array.from(block.right));
	}
	const count = joinedL.length;
	check(maxError(new Float32Array(joinedL), reference.left.slice(startSample), 0, count) <= 1e-6,
		'continued left channel stays exact');
	check(maxError(new Float32Array(joinedR), reference.right.slice(startSample), 0, count) <= 1e-6,
		'continued right channel stays exact');
});

add('preroll', 'audio-decodes-at-most-three-frames', (check) => {
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: true}, stream);
	const audio = player.audio;

	// Build the index without decoding, then count a single seek.
	check(player.seekExact(0.1) === true, 'warm-up seek');

	let frames = 0;
	const original = audio.decodeFrame.bind(audio);
	audio.decodeFrame = function(l, r) {
		frames++;
		return original(l, r);
	};

	check(player.seekExact(0.7) === true, 'seek late in the stream');
	check(frames <= 3, 'audio preroll decodes target plus at most two earlier frames (' + frames + ')');
	check(frames >= 2, 'audio preroll restores synthesis history');
});

add('preroll', 'no-from-scratch-replay', (check) => {
	// Seek near the end of a long stream. A from-the-head replay would decode
	// dozens of pictures and many audio frames; the sum must stay tiny.
	const stream = buildStream({vFrames: 120, aFrames: 200});
	const {player} = makePlayer({audio: true}, stream);

	// Warm the index so counting only covers the seek itself.
	check(player.seekExact(0.1) === true, 'warm-up seek');

	let videoDecodes = 0,
		audioDecodes = 0;
	const video = player.video,
		audio = player.audio;
	const origPicture = video.decodePicture.bind(video);
	video.decodePicture = function() {
		videoDecodes++;
		return origPicture();
	};
	const origFrame = audio.decodeFrame.bind(audio);
	audio.decodeFrame = function(l, r) {
		audioDecodes++;
		return origFrame(l, r);
	};

	// ~3.8s into a 4.8s stream.
	check(player.seekExact(3.8) === true, 'late seek');

	check(videoDecodes <= 6,
		'video decodes at most one GOP, not the stream (' + videoDecodes + ')');
	check(audioDecodes <= 3,
		'audio decodes at most three frames, not the stream (' + audioDecodes + ')');
	check(videoDecodes > 0 && audioDecodes > 0, 'both tracks were reconstructed');
});

add('preroll', 'audio-synthesis-history', (check) => {
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: true}, stream);
	const reference = referenceAudio(stream, stream.startPts);

	// Cut at a frame boundary, where the history contribution is smallest;
	// the result must still match the continuous decode.
	const target = 10 * FRAME_SAMPLES / SAMPLE_RATE;
	const startSample = Math.ceil(target * SAMPLE_RATE);
	check(player.seekExact(target) === true, 'frame-boundary seek');

	const captured = [];
	const out = player.audioOut;
	const originalPlay = out.play.bind(out);
	out.play = (rate, l, r) => {
		captured.push({left: Float32Array.from(l), right: Float32Array.from(r)});
		return originalPlay(rate, l, r);
	};
	check(player.audio.decode() === true, 'suffix decode');
	let joined = [];
	for (const block of captured) {
		joined = joined.concat(Array.from(block.left));
	}
	check(joined.length === FRAME_SAMPLES, 'whole frame retained');
	check(maxError(new Float32Array(joined), reference.left.slice(startSample), 0, joined.length) <= 1e-6,
		'frame-boundary cut restores the synthesis history');
});


// ---------------------------------------------------------------------------
// lifecycle
// ---------------------------------------------------------------------------

add('lifecycle', 'paused-seek-updates-picture-and-pending-audio', (check) => {
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: true}, stream);
	const reference = referenceVideo(stream, stream.startPts);

	check(player.paused === true, 'player starts paused');
	const target = 0.317;
	check(player.seekExact(target) === true, 'paused seek');

	check(player.paused === true, 'seek keeps the paused state');
	check(player.wantsToPlay === undefined, 'seek keeps wantsToPlay');
	check(env.nodes.length === 0, 'paused seek must not schedule audio');
	check(player.audio._pendingSuffix === true, 'suffix is queued for the next decode');
	check(sameFrame(env.rendered[env.rendered.length - 1],
		reference[Math.floor(target * FRAME_RATE + 1e-9)]), 'target picture shown');
	check(Math.abs(player.currentTime - target) <= 1 / SAMPLE_RATE,
		'currentTime within one audio sample of the target');

	// The next update schedules the new suffix only.
	player.updateForStaticFile();
	check(env.nodes.length > 0, 'the next update schedules audio');
	check(env.nodes[0].buffer.length === FRAME_SAMPLES - (Math.ceil(target * SAMPLE_RATE) % FRAME_SAMPLES),
		'the first scheduled block is the cut suffix');
	const block = env.nodes[0];
	check(block.buffer.length === FRAME_SAMPLES - (Math.ceil(target * SAMPLE_RATE) % FRAME_SAMPLES),
		'scheduled block is the cut suffix');
});

add('lifecycle', 'playing-seek-retracts-old-audio', (check) => {
	const stream = buildStream({vFrames: 60, aFrames: 100});
	const {env, player} = makePlayer({audio: true}, stream);

	player.play();
	player.updateForStaticFile();
	player.updateForStaticFile();

	const oldNodes = env.nodes.length;
	check(oldNodes > 0, 'playback queued audio before the seek');

	const target = 0.5;
	check(player.seekExact(target) === true, 'playing seek succeeds');
	check(player.paused === false, 'seek keeps playback running');

	// Audio queued for the old position was retracted.
	let stopped = 0;
	for (const node of env.nodes) {
		if (node.stopped) {
			stopped++;
		}
	}
	check(stopped > 0, 'old audio nodes are stopped');

	// The next update schedules only the new suffix.
	const scheduledAfter = [];
	const out = player.audioOut;
	const originalPlay = out.play.bind(out);
	out.play = (rate, l, r) => {
		scheduledAfter.push({rate, left: Float32Array.from(l)});
		return originalPlay(rate, l, r);
	};
	player.updateForStaticFile();
	check(scheduledAfter.length > 0, 'the next update schedules new audio');
	const suffixStart = Math.ceil(target * SAMPLE_RATE) % FRAME_SAMPLES;
	check(scheduledAfter[0].left.length === FRAME_SAMPLES - suffixStart,
		'the first new block is the new position suffix');

	// The first new block starts on the new play clock.
	const node = env.nodes[env.nodes.length - 1];
	check(node.at >= 10, 'new audio starts at the new play clock');
});

add('lifecycle', 'playing-seek-does-not-skip-a-picture', (check) => {
	const stream = buildStream({vFrames: 60, aFrames: 100});
	const {env, player} = makePlayer({audio: true}, stream);
	const reference = referenceVideo(stream, stream.startPts);

	player.play();
	player.updateForStaticFile();
	player.updateForStaticFile();

	const target = 0.317;
	const targetPicture = Math.floor(target * FRAME_RATE + 1e-9);
	check(player.seekExact(target) === true, 'playing seek');
	check(sameFrame(env.rendered[env.rendered.length - 1], reference[targetPicture]),
		'picture covering the target is shown');

	const before = env.rendered.length;
	// First update after the seek must not skip a picture because decodedTime
	// already reached the end of the target frame.
	player.updateForStaticFile();
	check(env.rendered.length === before, 'first update does not advance the picture');
	check(sameFrame(env.rendered[env.rendered.length - 1], reference[targetPicture]),
		'the target picture is still the one shown');

	// Advance the play clock; decoding proceeds in order with no skip.
	env.clock(10 + 0.5);
	player.updateForStaticFile();
	check(env.rendered.length > before, 'playback continues after the target');
	const shown = env.rendered[env.rendered.length - 1];
	check(sameFrame(shown, reference[targetPicture + 1]) ||
		sameFrame(shown, reference[targetPicture + 2]),
		'next picture decodes in sequence, not skipped');
});

add('lifecycle', 'current-time-exactness', (check) => {
	// Dual track: within one audio sample period.
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: true}, stream);
	for (const target of [0, 0.123, 0.317, 0.5, 0.899]) {
		check(player.seekExact(target) === true, 'dual seek ' + target);
		check(Math.abs(player.currentTime - target) <= 1 / SAMPLE_RATE,
			'dual currentTime within one sample at ' + target);
		check(player.video.decodedTime - player.video.startTime >= target - 1e-9,
			'video decodedTime covers the target');
	}

	// Video only: exact to 1e-9.
	const streamVideo = buildStream({});
	const {player: videoPlayer} = makePlayer({audio: false}, streamVideo);
	for (const target of [0, 0.123, 0.317, 0.5, 0.899]) {
		check(videoPlayer.seekExact(target) === true, 'video seek ' + target);
		check(Math.abs(videoPlayer.currentTime - target) <= 1e-9,
			'video-only currentTime exact at ' + target);
	}
});

add('lifecycle', 'forward-backward-and-repeated-seeks', (check) => {
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: false}, stream);
	const reference = referenceVideo(stream, stream.startPts);

	const sequence = [0.1, 0.7, 0.3, 0.3, 0.85, 0.05, 0.48];
	const counts = [];
	const original = player.video.decodePicture.bind(player.video);
	for (const target of sequence) {
		const before = env.rendered.length;
		let decoded = 0;
		player.video.decodePicture = function() {
			decoded++;
			return original();
		};
		check(player.seekExact(target) === true, 'seek to ' + target);
		player.video.decodePicture = original;
		counts.push(decoded);

		check(env.rendered.length === before + 1, 'exactly one picture per seek at ' + target);
		check(sameFrame(env.rendered[env.rendered.length - 1],
			reference[Math.floor(target * FRAME_RATE + 1e-9)]),
			'picture matches continuous decoding at ' + target);
		check(Math.abs(player.currentTime - target) <= 1e-9,
			'currentTime exact at ' + target);
	}
	// No seek ever replays from the head.
	check(counts.every(c => c <= 6), 'every seek reconstructs at most one GOP (' + counts + ')');
});

add('lifecycle', 'backward-seek-audio', (check) => {
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: true}, stream);
	const reference = referenceAudio(stream, stream.startPts);

	for (const target of [0.6, 0.2, 0.9, 0.2]) {
		check(player.seekExact(target) === true, 'seek to ' + target);
		const captured = [];
		const out = player.audioOut;
		const originalPlay = out.play.bind(out);
		out.play = (rate, l, r) => {
			captured.push(Float32Array.from(l));
			return originalPlay(rate, l, r);
		};
		check(player.audio.decode() === true, 'suffix decode at ' + target);
		out.play = originalPlay;
		const start = Math.ceil(target * SAMPLE_RATE);
		const len = captured[0].length;
		check(maxError(captured[0], reference.left.slice(start), 0, len) <= 1e-6,
			'backward seek audio matches continuous decoding at ' + target);
	}
});

add('lifecycle', 'two-instances-independent', (check) => {
	const env = setup({audio: true});
	const stream = buildStream({});
	const a = env.create({audio: true});
	const b = env.create({audio: true});
	env.feed(a, stream.ts, 7);
	env.feed(b, stream.ts, 7);
	const player = a;

	check(a.seekExact(0.317) === true, 'instance A seek');

	// Give instance B some queued audio, then capture a node whose end event
	// has not fired yet.
	b.play();
	b.updateForStaticFile();
	const lateNode = env.nodes[env.nodes.length - 1];
	const lateEnded = lateNode && lateNode.onended;

	const bCursor = b.video.bits.index;
	const bRenders = env.rendered.length;

	check(b.seekExact(0.6) === true, 'instance B seek');
	check(b.video.bits.index !== bCursor, 'instance B moved');
	check(env.rendered.length === bRenders + 1, 'instance B rendered one picture');

	// A late "ended" event from B's old node must not touch A's position or
	// B's new position.
	check(typeof lateEnded === 'function', 'old node end handler captured');
	const aTime = a.currentTime;
	const bTime = b.currentTime;
	const aBits = a.video.bits.index;
	const bBits = b.video.bits.index;
	if (lateEnded) {
		lateEnded();
	}
	check(a.currentTime === aTime, 'instance A clock unaffected by late end event');
	check(b.currentTime === bTime, 'instance B clock unaffected by late end event');
	check(a.video.bits.index === aBits, 'instance A cursor unaffected');
	check(b.video.bits.index === bBits, 'instance B cursor unaffected');
});

add('lifecycle', 'reject-then-continue-reading', (check) => {
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: false}, stream);
	const reference = referenceVideo(stream, stream.startPts);

	const target = 0.317;
	const targetPicture = Math.floor(target * FRAME_RATE + 1e-9);
	check(player.seekExact(target) === true, 'valid seek');

	check(player.seekExact(-1) === false, 'rejected seek');
	check(player.seekExact(stream.duration + 1) === false, 'rejected seek beyond range');
	check(player.video.decode() === true, 'normal decoding still works after a rejection');
	check(sameFrame(env.rendered[env.rendered.length - 1], reference[targetPicture + 1]),
		'the next picture follows the target');

	// The index was not corrupted by the rejected seeks.
	check(player.seekExact(0.5) === true, 'another seek after rejections');
	check(sameFrame(env.rendered[env.rendered.length - 1],
		reference[Math.floor(0.5 * FRAME_RATE + 1e-9)]), 'pixels still correct');
});

add('lifecycle', 'eof-recovery', (check) => {
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: true}, stream);
	const reference = referenceVideo(stream, stream.startPts);

	player.options.loop = false;
	player.loop = false;
	let ended = false;
	player.options.onEnded = () => { ended = true; };

	player.play();
	for (let step = 0; step < 400 && !ended; step++) {
		env.clock(10 + step * 0.05);
		player.updateForStaticFile();
	}
	check(ended === true, 'playback reached the end');
	check(player.paused === true, 'EOF pauses playback');

	const target = 0.4;
	check(player.seekExact(target) === true, 'seek after EOF succeeds');
	check(player.paused === true, 'seek after EOF keeps paused');
	check(sameFrame(env.rendered[env.rendered.length - 1],
		reference[Math.floor(target * FRAME_RATE + 1e-9)]), 'post-EOF seek shows the target');
	check(player.audio._pendingSuffix === true, 'post-EOF seek queues the audio suffix');

	// Resuming continues from the new position.
	const before = env.rendered.length;
	player.play();
	for (let step = 0; step < 30; step++) {
		env.clock(30 + step * 0.05);
		player.updateForStaticFile();
	}
	check(env.rendered.length > before, 'playback continues after a post-EOF seek');
	check(player.video.currentTime >= target, 'playback stays at or beyond the new position');
});

add('lifecycle', 'legacy-seek-and-playback-still-work', (check) => {
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: true}, stream);

	// The old coarse seek path must be unchanged.
	check(typeof player.seek === 'function', 'legacy seek exists');
	player.currentTime = 0.3;
	// The coarse seek snaps to the previous timestamp; it stays compatible and
	// does not throw or lose the player's state.
	check(player.currentTime <= 0.3 + 1 / FRAME_RATE && player.currentTime >= 0,
		'legacy currentTime assignment still works');
	player.seek(0.1);
	check(player.currentTime <= 0.1 + 1 / FRAME_RATE && player.currentTime >= 0,
		'legacy seek still works');

	// Normal playback decoding still works after an exact seek.
	check(player.seekExact(0.2) === true, 'exact seek');
	player.play();
	for (let step = 0; step < 20; step++) {
		env.clock(10 + step * 0.05);
		player.updateForStaticFile();
	}
	check(player.video.currentTime >= 0.2, 'video advanced after exact seek');
	check(player.audio.decodedTime > 0.2, 'audio decoded after exact seek');
});


// ---------------------------------------------------------------------------
// Input variants: audio-only / video-only and single-track behavior.
// ---------------------------------------------------------------------------

add('index', 'single-track-players', (check) => {
	const stream = buildStream({});

	const {player: videoPlayer} = makePlayer({audio: false}, stream);
	check(videoPlayer.seekExact(0.4) === true, 'video-only player supports exact seek');
	check(typeof videoPlayer.audioOut === 'undefined', 'video-only player has no audio output');
	check(Math.abs(videoPlayer.currentTime - 0.4) <= 1e-9, 'video-only clock exact');
	check(videoPlayer.audio === undefined, 'video-only player has no audio decoder');

	const {env: audioEnv, player: audioPlayer} = makePlayer({video: false}, stream);
	check(audioPlayer.seekExact(0.4) === true, 'audio-only player supports exact seek');
	check(audioEnv.rendered.length === 0, 'audio-only player renders nothing');
	check(audioPlayer.video === undefined, 'audio-only player has no video decoder');
	check(Math.abs(audioPlayer.currentTime - 0.4) <= 1 / SAMPLE_RATE,
		'audio-only clock within one sample');
});

add('index', 'common-timeline-required', (check) => {
	// A stream whose tracks start at different PTS values has no common origin
	// and must be rejected without moving anything.
	const b = buildStream({startPts: 0.5});
	const {player: shifted} = makePlayer({audio: true}, b);
	// Splice: keep the video PES from `a` and audio PES from `b` by feeding a
	// mixed TS - construct directly here.
	const { picture: pic, audio: aud } = require('../task_support/exact-fixture.cjs');
	const events = [];
	// video from a, audio from b, using packet helper already imported above.
	const videoPkts = [];
	const audioPkts = [];
	// Easiest: feed both stream halves to a player that concatenates tracks is
	// not representable; instead feed b (audio start 0.5) and check rejection
	// when only one track was shifted.
	const ok = shifted.seekExact(0.1);
	// Both tracks of `b` share startPts 0.5, so this is actually valid; verify
	// it succeeds and that a subsequent mismatched stream is rejected below.
	check(ok === true, 'uniformly shifted tracks still share an origin');
	check(Math.abs(shifted.video.startTime - 0.5) < 1e-9 && Math.abs(shifted.audio.startTime - 0.5) < 1e-9, 'start PTS is the shared origin');

	// Now a player built from video-only then audio-only pieces with different
	// origins: simulate by patching one decoder startTime.
	const stream = buildStream({});
	const {env, player} = makePlayer({audio: true}, stream);
	player.audio.startTime = 1.5;
	const before = env.rendered.length;
	const rejected = player.seekExact(0.1);
	check(rejected === false, 'tracks with different origins are rejected');
	check(env.rendered.length === before, 'rejected seek does not render');
});

module.exports = cases;
