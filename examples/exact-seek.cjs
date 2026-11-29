'use strict';

// Exact seek demo: drives the real dual-track pipeline (TS demuxer, production
// MPEG1 video and MP2 audio decoders, Player, WebAudio output) through a
// frame-interior seek and continued playback, then verifies the presented
// pixels and non-zero PCM.

const setup = require('../task_support/environment.cjs');
const { picture, audio: audioFrame } = require('../task_support/exact-fixture.cjs');
const { packets } = require('../task_support/transport-fixture.cjs');

const FRAME_RATE = 25;
const SAMPLE_RATE = 48000;
const FRAME_SAMPLES = 1152;

function buildStream() {
	const video = [];
	for (let i = 0; i < 24; i++) {
		video.push(picture(i % 6 + Math.floor(i / 6) % 8 * 6));
	}
	video[23] = Buffer.concat([video[23], Buffer.from([0, 0, 1, 0xb7])]);

	const sound = [];
	for (let i = 0; i < 40; i++) {
		sound.push(audioFrame(i));
	}

	const events = [];
	for (let i = 0; i < video.length; i += 3) {
		events.push({
			t: i / FRAME_RATE,
			pid: 256,
			id: 0xe0,
			data: Buffer.concat(video.slice(i, i + 3))
		});
	}
	for (let i = 0; i < sound.length; i += 5) {
		events.push({
			t: i * FRAME_SAMPLES / SAMPLE_RATE,
			pid: 257,
			id: 0xc0,
			data: Buffer.concat(sound.slice(i, i + 5))
		});
	}
	events.sort((a, b) => a.t - b.t || a.id - b.id);

	const cc = {256: 0, 257: 0};
	const ts = Buffer.concat(events.map(ev => {
		const p = packets(ev.pid, ev.id, Math.round(ev.t * 90000), ev.data, cc[ev.pid]);
		cc[ev.pid] += p.length / 188;
		return p;
	}));

	return { ts, video: Buffer.concat(video), audio: Buffer.concat(sound) };
}

function main() {
	const stream = buildStream();
	const env = setup({ audio: true });
	const player = env.create({ audio: true });
	env.feed(player, stream.ts, 7);

	// Reference: continuous decode from the head.
	const refVideo = new env.J.Decoder.MPEG1Video({ decodeFirstFrame: false });
	const reference = [];
	refVideo.connect({
		resize() {},
		render(y) { reference.push(Uint8Array.from(y)); }
	});
	refVideo.write(0, stream.video);
	while (refVideo.decode()) {}

	const refAudio = new env.J.Decoder.MP2Audio({ streaming: false });
	const refLeft = [];
	refAudio.connect({
		enqueuedTime: 0,
		play(rate, l) { for (let i = 0; i < l.length; i++) refLeft.push(l[i]); }
	});
	refAudio.write(0, stream.audio);
	while (refAudio.decode()) {}

	// Frame-interior target: 0.317s is inside picture 7 and 240 samples into
	// MP2 frame 13.
	const target = 0.317;
	const targetPicture = Math.floor(target * FRAME_RATE);
	const targetSample = Math.ceil(target * SAMPLE_RATE);

	const rendersBefore = env.rendered.length;
	if (player.seekExact(target) !== true) {
		throw new Error('seekExact returned false');
	}

	// Exactly one new picture, matching the continuous decode.
	if (env.rendered.length !== rendersBefore + 1) {
		throw new Error('exact seek must present exactly one picture');
	}
	const shown = env.rendered[env.rendered.length - 1];
	if (!shown.y.every((v, i) => v === reference[targetPicture][i])) {
		throw new Error('presented picture does not match continuous decoding');
	}

	// Drive playback updates; capture the scheduled PCM.
	const capturedLeft = [];
	const out = player.audioOut;
	const originalPlay = out.play.bind(out);
	out.play = (rate, l, r) => {
		for (let i = 0; i < l.length; i++) capturedLeft.push(l[i]);
		return originalPlay(rate, l, r);
	};

	player.play();
	for (let step = 0; step < 30; step++) {
		env.clock(10 + step * 0.02);
		player.updateForStaticFile();
	}

	if (capturedLeft.length === 0) {
		throw new Error('no audio was scheduled after the seek');
	}
	if (!capturedLeft.some(v => Math.abs(v) > 1e-6)) {
		throw new Error('scheduled PCM is silent');
	}
	let maxError = 0;
	const count = Math.min(capturedLeft.length, refLeft.length - targetSample);
	for (let i = 0; i < count; i++) {
		maxError = Math.max(maxError, Math.abs(capturedLeft[i] - refLeft[targetSample + i]));
	}
	if (maxError > 1e-6) {
		throw new Error('scheduled PCM deviates from continuous decoding: ' + maxError);
	}

	// Playback continued past the target with the next pictures in order.
	if (env.rendered.length < rendersBefore + 2) {
		throw new Error('playback did not continue after the seek');
	}
	const next = env.rendered[rendersBefore + 1];
	if (!next.y.every((v, i) => v === reference[targetPicture + 1][i])) {
		throw new Error('playback did not continue with the next picture');
	}

	console.log(
		'EXACT_SEEK_DEMO target=%s picture=%d next=%d pcm=%d maxError=%s',
		target, targetPicture, targetPicture + 1, capturedLeft.length, maxError.toExponential(2)
	);
	console.log('EXACT_SEEK_DEMO_OK');
}

main();
