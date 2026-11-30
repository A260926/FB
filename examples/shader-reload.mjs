// Shader chunk hot-reload example.
//
// Draws a small scene through the normal render entry (renderScene -> beginRender /
// renderRenderableItem / endRender), records the actual GL operations of the frame before
// and after a replaceShaderChunks() call, and writes { before, after } to a JSON file.
//
// Usage: node --import ./task_support/register.mjs examples/shader-reload.mjs <output.json>
//
// This runs against the recording WebGL2 device in task_support, so it needs no window
// and no real GPU. Replace the device with a canvas context in a browser to render for real.

import fs from 'node:fs';
import path from 'node:path';
import {
	WebGLRenderer,
	ScreenRenderTarget,
	Scene,
	Camera,
	Mesh,
	Geometry,
	Buffer,
	Attribute,
	ShaderMaterial
} from '../src/main.js';
import { recordingGL } from '../task_support/recording-gl.mjs';

const EVENT_OPS = ['program', 'attribute', 'uniform', 'draw'];

function record(records, from) {
	return records
		.slice(from)
		.filter(r => EVENT_OPS.includes(r.op))
		.map(r => {
			switch (r.op) {
				case 'program':
					return { op: 'program', program: r.program };
				case 'attribute':
					return { op: 'attribute', vao: r.vao, location: r.location, size: r.size };
				case 'uniform':
					return { op: 'uniform', program: r.program, name: r.name, value: r.value };
				case 'draw':
					return { op: 'draw', program: r.program, vao: r.vao, start: r.start, count: r.count };
				default:
					return { op: r.op };
			}
		});
}

function main() {
	const outputPath = process.argv[2];

	if (!outputPath) {
		console.error('Usage: node examples/shader-reload.mjs <output.json>');
		process.exit(1);
	}

	const { gl, records } = recordingGL();
	const renderer = new WebGLRenderer(gl);

	// Publish renderer-local overrides before building anything. No program is resident
	// yet, so this does not compile anything.
	renderer.replaceShaderChunks({
		effect_chain: '#include <effect_mid>',
		effect_mid: '#define EFFECT_TINT vec3(1.0, 0.5, 0.25)'
	});

	const geometry = new Geometry();
	geometry.addAttribute(
		'a_Position',
		new Attribute(new Buffer(new Float32Array([0, 0, 0, 1, 0, 0, 0, 1, 0]), 3), 3)
	);

	const material = new ShaderMaterial({
		name: 'shader-reload-example',
		defines: { EXAMPLE: 1 },
		uniforms: { u_Tint: [0.2, 0.4, 0.6, 1] },
		vertexShader: `
			attribute vec3 a_Position;
			#include <common_vert>
			#include <effect_chain>
			void main() {
				gl_Position = u_ProjectionView * u_Model * vec4(a_Position, 1.0);
			}
		`,
		fragmentShader: `
			uniform vec4 u_Tint;
			void main() { gl_FragColor = u_Tint; }
		`
	});

	const mesh = new Mesh(geometry, material);
	const scene = new Scene();
	const camera = new Camera();
	scene.add(mesh);
	scene.updateMatrix();
	camera.updateMatrix();
	scene.updateRenderStates(camera);
	scene.updateRenderQueue(camera);

	const renderTarget = new ScreenRenderTarget({ width: 64, height: 64 });

	// Frame before the update.
	const beforeStart = records.length;
	renderer.renderScene(scene, camera, renderTarget);
	const before = record(records, beforeStart);

	// Hot-replace a chunk that is nested two levels deep. The scene, material, uniforms,
	// defines and geometry objects are reused as-is.
	const result = renderer.replaceShaderChunks({
		effect_mid: '#define EFFECT_TINT vec3(0.25, 0.75, 1.0)'
	});

	// As if a new frame begins: refresh the scene render states so the normal entry is used.
	scene.updateRenderStates(camera);

	const afterStart = records.length;
	renderer.renderScene(scene, camera, renderTarget);
	const after = record(records, afterStart);

	const data = {
		before,
		after,
		updatedPrograms: result.updatedPrograms
	};

	fs.mkdirSync(path.dirname(path.resolve(outputPath)), { recursive: true });
	fs.writeFileSync(outputPath, JSON.stringify(data, null, 2));

	console.log(`EXAMPLE_OK updatedPrograms=${result.updatedPrograms} before=${before.length} after=${after.length}`);
}

main();
