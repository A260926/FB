import {
	WebGLRenderer,
	ScreenRenderTarget,
	Scene,
	Camera,
	Mesh,
	Geometry,
	Buffer,
	Attribute,
	ShaderMaterial,
	ShaderChunk
} from '../src/main.js';
import { recordingGL } from '../task_support/recording-gl.mjs';

// ---------------------------------------------------------------------------
// Harness helpers
//
// These build real WebGLRenderer / WebGLMaterials / WebGLPrograms / WebGLProgram
// instances on top of the recording device. The device only supplies compile
// results, reflected locations and resource lifetimes; program caching, chunk
// dependency tracking and the replacement transaction all run in production code.
// ---------------------------------------------------------------------------

function createRenderer() {
	const device = recordingGL();
	const renderer = new WebGLRenderer(device.gl);
	return { renderer, gl: device.gl, records: device.records };
}

function createGeometry() {
	const geometry = new Geometry();
	geometry.addAttribute(
		'a_Position',
		new Attribute(new Buffer(new Float32Array([0, 0, 0, 1, 0, 0, 0, 1, 0]), 3), 3)
	);
	return geometry;
}

function createMaterial(options = {}) {
	return new ShaderMaterial({
		name: options.name || 'reload-test',
		defines: options.defines || { TAG: 'A' },
		uniforms: options.uniforms || { u_Tint: [1, 0.5, 0.25, 1] },
		vertexShader: options.vertexShader,
		fragmentShader: options.fragmentShader
	});
}

function createRenderable(material, geometry = createGeometry()) {
	const mesh = new Mesh(geometry, material);
	const scene = new Scene();
	const camera = new Camera();
	scene.add(mesh);
	scene.updateMatrix();
	camera.updateMatrix();
	scene.updateRenderStates(camera);
	scene.updateRenderQueue(camera);

	return {
		scene,
		camera,
		mesh,
		geometry,
		material,
		states: scene.getRenderStates(camera),
		renderTarget: new ScreenRenderTarget({ width: 32, height: 32 }),
		renderItem: {
			object: mesh,
			geometry: geometry,
			material: material,
			group: null
		}
	};
}

function draw(renderer, context) {
	renderer.beginRender(context.renderTarget);
	renderer.renderRenderableItem(context.renderItem, context.states, {});
	renderer.endRender();
}

function drawItem(renderer, context, renderItem) {
	renderer.beginRender(context.renderTarget);
	renderer.renderRenderableItem(renderItem, context.states, {});
	renderer.endRender();
}

function drawItems(renderer, context, renderItems) {
	renderer.beginRender(context.renderTarget);
	for (let i = 0; i < renderItems.length; i++) {
		renderer.renderRenderableItem(renderItems[i], context.states, {});
	}
	renderer.endRender();
}

function makeRenderItem(context, material, geometry) {
	return {
		object: context.mesh,
		geometry: geometry || context.geometry,
		material: material || context.material,
		group: null
	};
}

function opCount(records, op) {
	return records.filter(r => r.op === op).length;
}

function linkRecords(records) {
	return records.filter(r => r.op === 'link');
}

function programRandom(id) {
	return 'p' + id;
}

const baseVertex = `
attribute vec3 a_Position;
#include <common_vert>
#include <reload_top>
void main() {
    gl_Position = u_ProjectionView * u_Model * vec4(a_Position, 1.0);
}`;

const baseFragment = `
uniform vec4 u_Tint;
void main() { gl_FragColor = u_Tint; }`;

// Top -> mid -> leaf, two nesting levels.
const chunksInitial = {
	reload_top: '#include <reload_mid>',
	reload_mid: '#include <reload_leaf_a>',
	reload_leaf_a: '#define RELOAD_LEAF A'
};

function installChunks(renderer, chunks) {
	// Draw nothing; just publish the overrides so the following draw uses them.
	// No resident program references them yet, so no recompile is needed.
	return renderer.replaceShaderChunks(chunks);
}

function buildProgramFor(renderer, context, material) {
	renderer.beginRender(context.renderTarget);
	renderer.renderRenderableItem(makeRenderItem(context, material), context.states, {});
	renderer.endRender();
}

function getMaterialProperties(renderer, material) {
	return renderer._materials.get(material);
}

function currentProgram(renderer, material) {
	return getMaterialProperties(renderer, material).currentProgram;
}

// ---------------------------------------------------------------------------
// Cases
// ---------------------------------------------------------------------------

const cases = [];

// --- dependencies ----------------------------------------------------------

cases.push({
	group: 'dependencies',
	name: 'nested include two levels deep is rebuilt and dependency is tracked',
	run(check) {
		const { renderer, gl, records } = createRenderer();
		installChunks(renderer, chunksInitial);

		const material = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const context = createRenderable(material);
		buildProgramFor(renderer, context, material);

		const firstProgram = currentProgram(renderer, material);
		const linksBefore = opCount(records, 'link');
		const drawCountBefore = opCount(records, 'draw');

		// leaf is two levels below the shader root
		const result = renderer.replaceShaderChunks({ reload_leaf_a: '#define RELOAD_LEAF B' });
		check(result.updatedPrograms === 1, 'nested two-level leaf update should rebuild exactly one program');
		check(opCount(records, 'link') === linksBefore + 1, 'one link should be issued for the rebuilt program');

		const secondProgram = currentProgram(renderer, material);
		check(secondProgram !== firstProgram, 'material must point at the rebuilt program');
		check(secondProgram.vshaderSource.includes('RELOAD_LEAF B'), 'new program must embed the new nested chunk source');
		check(firstProgram.program === undefined, 'old program GL object must be released');

		draw(renderer, context);
		check(records.filter(r => r.op === 'draw').length === drawCountBefore + 1, 'the rebuilt program draws');
		check(records.some(r => r.op === 'draw' && r.program === secondProgram.program.id), 'draw must use the rebuilt program');
	}
});

cases.push({
	group: 'dependencies',
	name: 'chunk rewired to a new dependency propagates through the new relationship next update',
	run(check) {
		const { renderer, records } = createRenderer();
		installChunks(renderer, chunksInitial);

		const material = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const context = createRenderable(material);
		buildProgramFor(renderer, context, material);

		// Rewire the middle chunk from leaf_a to leaf_b.
		const rewired = renderer.replaceShaderChunks({
			reload_mid: '#include <reload_leaf_b>',
			reload_leaf_b: '#define RELOAD_LEAF_BB 1'
		});
		check(rewired.updatedPrograms === 1, 'rewiring the middle chunk should rebuild the program');

		const afterRewire = currentProgram(renderer, material);
		const linksBefore = opCount(records, 'link');

		// Now updating the *new* dependency must propagate.
		const followUp = renderer.replaceShaderChunks({ reload_leaf_b: '#define RELOAD_LEAF_BB 2' });
		check(followUp.updatedPrograms === 1, 'update of the new dependency should propagate');
		check(opCount(records, 'link') === linksBefore + 1, 'propagation should link one candidate program');

		const afterFollowUp = currentProgram(renderer, material);
		check(afterFollowUp !== afterRewire, 'program must be rebuilt again through the new relationship');
		check(afterFollowUp.vshaderSource.includes('RELOAD_LEAF_BB 2'), 'new source must contain the updated dependency');

		// The old dependency is no longer part of the graph; updating it must not recompile.
		const linksBeforeOld = opCount(records, 'link');
		const detachedUpdate = renderer.replaceShaderChunks({ reload_leaf_a: '#define RELOAD_LEAF A2' });
		check(detachedUpdate.updatedPrograms === 0, 'an unused old dependency must not trigger a recompile');
		check(opCount(records, 'link') === linksBeforeOld, 'no link should be issued for an unused old dependency');

		draw(renderer, context);
		check(records.filter(r => r.op === 'draw').length > 0, 'program must still draw after propagation');
	}
});

cases.push({
	group: 'dependencies',
	name: 'chunk shared across vertex and fragment stages rebuilds one program',
	run(check) {
		const { renderer, records } = createRenderer();
		installChunks(renderer, { reload_shared: '#define SHARED_STAGE 1' });

		const material = createMaterial({
			vertexShader: `
attribute vec3 a_Position;
#include <common_vert>
#include <reload_shared>
void main() { gl_Position = u_ProjectionView * u_Model * vec4(a_Position, 1.0); }`,
			fragmentShader: `
#include <reload_shared>
uniform vec4 u_Tint;
void main() { gl_FragColor = u_Tint; }`
		});
		const context = createRenderable(material);
		buildProgramFor(renderer, context, material);

		const linksBefore = opCount(records, 'link');
		const result = renderer.replaceShaderChunks({ reload_shared: '#define SHARED_STAGE 2' });
		check(result.updatedPrograms === 1, 'a chunk shared by both stages must rebuild the program once');
		check(opCount(records, 'link') === linksBefore + 1, 'exactly one candidate link for a cross-stage shared chunk');

		const program = currentProgram(renderer, material);
		check(program.vshaderSource.includes('SHARED_STAGE 2'), 'vertex source uses the new chunk');
		check(program.fshaderSource.includes('SHARED_STAGE 2'), 'fragment source uses the new chunk');
	}
});

cases.push({
	group: 'dependencies',
	name: 'resident variants not touched by the update keep their program identity',
	run(check) {
		const { renderer, records } = createRenderer();
		installChunks(renderer, chunksInitial);

		const materialA = createMaterial({ name: 'variant-a', vertexShader: baseVertex, fragmentShader: baseFragment });
		const contextA = createRenderable(materialA);
		buildProgramFor(renderer, contextA, materialA);

		// A second, independent material that does not reference the reload chunks.
		const materialB = createMaterial({
			name: 'variant-b',
			vertexShader: 'attribute vec3 a_Position; void main() { gl_Position = vec4(a_Position, 1.0); }',
			fragmentShader: 'uniform vec4 u_Tint; void main() { gl_FragColor = u_Tint; }'
		});
		const contextB = createRenderable(materialB);
		buildProgramFor(renderer, contextB, materialB);

		const programB = currentProgram(renderer, materialB);
		const linksBefore = opCount(records, 'link');

		const result = renderer.replaceShaderChunks({ reload_leaf_a: '#define RELOAD_LEAF CHANGED' });
		check(result.updatedPrograms === 1, 'only the affected variant should be rebuilt');
		check(opCount(records, 'link') === linksBefore + 1, 'the unrelated variant must not be linked again');
		check(currentProgram(renderer, materialB) === programB, 'unrelated variant must keep its program identity');
		check(currentProgram(renderer, materialA) !== programB, 'affected variant must change program');

		draw(renderer, contextB);
		check(records.some(r => r.op === 'draw' && r.program === programB.program.id), 'unrelated variant still draws with its own program');
	}
});

cases.push({
	group: 'dependencies',
	name: 'two renderers have isolated override tables and program caches',
	run(check) {
		const one = createRenderer();
		const two = createRenderer();

		installChunks(one.renderer, chunksInitial);
		installChunks(two.renderer, chunksInitial);

		const materialOne = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const contextOne = createRenderable(materialOne);
		buildProgramFor(one.renderer, contextOne, materialOne);

		const materialTwo = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const contextTwo = createRenderable(materialTwo);
		buildProgramFor(two.renderer, contextTwo, materialTwo);

		const programTwo = currentProgram(two.renderer, materialTwo);
		const twoLinksBefore = opCount(two.records, 'link');

		const result = one.renderer.replaceShaderChunks({ reload_leaf_a: '#define RELOAD_ONLY_ONE 1' });
		check(result.updatedPrograms === 1, 'the first renderer rebuilds its program');
		check(opCount(two.records, 'link') === twoLinksBefore, 'the second renderer must not compile anything');
		check(currentProgram(two.renderer, materialTwo) === programTwo, 'the second renderer program must keep its identity');
		check(currentProgram(two.renderer, materialTwo).vshaderSource.includes('RELOAD_LEAF A'), 'the second renderer must still use the original chunk');

		// Applying the same override on the second renderer proves it had not been applied there.
		const secondResult = two.renderer.replaceShaderChunks({ reload_leaf_a: '#define RELOAD_ONLY_ONE 1' });
		check(secondResult.updatedPrograms === 1, 'the second renderer applies the override independently');

		// The exported table is a shared module value and must never be mutated.
		check(ShaderChunk.reload_leaf_a === undefined, 'exported ShaderChunk must not gain renderer overrides');
		check(ShaderChunk.reload_top === undefined, 'exported ShaderChunk must not gain renderer overrides');
	}
});

cases.push({
	group: 'dependencies',
	name: 'an override published without a resident reference is used by programs built later',
	run(check) {
		const { renderer, records } = createRenderer();
		installChunks(renderer, chunksInitial);

		const material = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const context = createRenderable(material);
		buildProgramFor(renderer, context, material);

		const residentBefore = renderer._programs._programs.length;
		const linksBefore = opCount(records, 'link');

		// No resident program includes reload_new, so nothing is recompiled.
		const result = renderer.replaceShaderChunks({ reload_new: 'float reloadNew = 1.0;' });
		check(result.updatedPrograms === 0, 'an unreferenced override does not recompile anything');
		check(opCount(records, 'link') === linksBefore, 'no link for an unreferenced override');
		check(renderer._programs._programs.length === residentBefore, 'resident program list is untouched');

		// A new material that includes the newly overridden name must pick it up.
		const laterMaterial = createMaterial({
			name: 'later',
			defines: { TAG: 'LATER' },
			vertexShader: `
attribute vec3 a_Position;
#include <reload_new>
void main() { gl_Position = vec4(a_Position, 1.0); }`,
			fragmentShader: baseFragment
		});
		const laterContext = createRenderable(laterMaterial);
		buildProgramFor(renderer, laterContext, laterMaterial);

		const program = currentProgram(renderer, laterMaterial);
		check(program.vshaderSource.includes('float reloadNew = 1.0;'), 'a later program resolves the published override');
		check(program.chunkDependencies.has('reload_new'), 'the later program records the new dependency');
	}
});

cases.push({
	group: 'dependencies',
	name: 'a replaced chunk that includes a new dependency rebuilds programs reaching it',
	run(check) {
		const { renderer, records } = createRenderer();
		installChunks(renderer, chunksInitial);

		const material = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const context = createRenderable(material);
		buildProgramFor(renderer, context, material);

		const linksBefore = opCount(records, 'link');

		// reload_top is an ancestor of the program's dependency set, but the program only
		// recorded names it actually expanded. Re-pointing it at a brand new chunk must
		// still rebuild the program through the recorded ancestor relationship.
		const result = renderer.replaceShaderChunks({
			reload_top: '#include <reload_brand_new>',
			reload_brand_new: '#define BRAND_NEW 1'
		});
		check(result.updatedPrograms === 1, 'a replaced ancestor chunk rebuilds dependents');
		check(opCount(records, 'link') === linksBefore + 1, 'one candidate link for the ancestor replacement');

		const program = currentProgram(renderer, material);
		check(program.vshaderSource.includes('#define BRAND_NEW 1'), 'the rebuilt source follows the new include');

		// The new dependency is now part of the graph and propagates on its next update.
		const follow = renderer.replaceShaderChunks({ reload_brand_new: '#define BRAND_NEW 2' });
		check(follow.updatedPrograms === 1, 'the new dependency propagates after being linked');
	}
});

// --- transaction -----------------------------------------------------------

cases.push({
	group: 'transaction',
	name: 'empty, identical and unreferenced updates do not recompile',
	run(check) {
		const { renderer, records } = createRenderer();
		installChunks(renderer, chunksInitial);

		const material = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const context = createRenderable(material);
		buildProgramFor(renderer, context, material);

		const program = currentProgram(renderer, material);
		const linksBefore = opCount(records, 'link');

		check(renderer.replaceShaderChunks({}).updatedPrograms === 0, 'empty update returns zero');
		check(renderer.replaceShaderChunks({ reload_leaf_a: '#define RELOAD_LEAF A' }).updatedPrograms === 0, 'identical update returns zero');
		check(renderer.replaceShaderChunks({ unused_chunk: 'float unused;' }).updatedPrograms === 0, 'unreferenced update returns zero');
		check(opCount(records, 'link') === linksBefore, 'none of these updates may compile anything');
		check(currentProgram(renderer, material) === program, 'program identity is preserved by no-op updates');
		check(opCount(records, 'deleteProgram') === 0, 'no program is destroyed by no-op updates');
	}
});

cases.push({
	group: 'transaction',
	name: 'one candidate succeeds then a later link failure rolls the whole batch back',
	run(check) {
		const { renderer, gl, records } = createRenderer();
		installChunks(renderer, chunksInitial);

		// Two variants of the same shader, both referencing the chunk. TAG drives the
		// selective failure through the recording device.
		const materialA = createMaterial({
			name: 'batch-a',
			defines: { TAG: 'A' },
			vertexShader: baseVertex,
			fragmentShader: baseFragment
		});
		const materialB = createMaterial({
			name: 'batch-b',
			defines: { TAG: 'B' },
			vertexShader: baseVertex,
			fragmentShader: baseFragment
		});
		const contextA = createRenderable(materialA);
		const contextB = createRenderable(materialB);
		buildProgramFor(renderer, contextA, materialA);
		buildProgramFor(renderer, contextB, materialB);

		const programA = currentProgram(renderer, materialA);
		const programB = currentProgram(renderer, materialB);
		const programCount = renderer.gpuMemory.programs;
		const linksBefore = opCount(records, 'link');
		const deletesBefore = opCount(records, 'deleteProgram');

		// Fail only the B variant, and only while the override marker is present.
		gl.failLink = source => source.includes('#define TAG B') && source.includes('ROLLBACK_MARKER');

		let error = null;
		try {
			renderer.replaceShaderChunks({ reload_leaf_a: '#define ROLLBACK_MARKER 1' });
		} catch (e) {
			error = e;
		}

		check(error instanceof Error, 'a failed candidate must throw an Error');
		check(/batch-b/.test(error.message), 'the error must identify the failing program');

		// The A candidate was prepared first (and linked successfully), then B failed.
		const candidateLinks = linkRecords(records).slice(linksBefore);
		check(candidateLinks.some(r => r.failed === false), 'the first candidate should have linked successfully');
		check(candidateLinks.some(r => r.failed === true), 'a later candidate should have failed to link');

		// Candidate resources prepared by this call are destroyed.
		check(opCount(records, 'deleteProgram') > deletesBefore, 'candidate GL programs must be released on failure');
		check(renderer.gpuMemory.programs === programCount, 'GPU program count must not change on failure');

		// The old programs, material state and reference counts remain usable.
		check(currentProgram(renderer, materialA) === programA, 'material A must keep its old program');
		check(currentProgram(renderer, materialB) === programB, 'material B must keep its old program');
		check(programA.program !== undefined && programB.program !== undefined, 'old GL programs must not be destroyed');

		const drawsBefore = opCount(records, 'draw');
		draw(renderer, contextA);
		draw(renderer, contextB);
		check(opCount(records, 'draw') === drawsBefore + 2, 'both original programs must still draw after the failure');
		check(records.filter(r => r.op === 'draw').slice(-2).every(r => r.program === programA.program.id || r.program === programB.program.id), 'rollback keeps drawing through the original programs');

		// The committed override table is unchanged: re-applying the original chunk content is a no-op.
		check(renderer.replaceShaderChunks({ reload_leaf_a: '#define RELOAD_LEAF A' }).updatedPrograms === 0, 'failed update must not publish its override');

		// Fix the device and retry the same update.
		gl.failLink = () => false;
		const retry = renderer.replaceShaderChunks({ reload_leaf_a: '#define ROLLBACK_MARKER 1' });
		check(retry.updatedPrograms === 2, 'retry after the fix should rebuild both variants');

		const newA = currentProgram(renderer, materialA);
		const newB = currentProgram(renderer, materialB);
		check(newA !== programA && newB !== programB, 'both materials must use rebuilt programs');
		check(newA.vshaderSource.includes('ROLLBACK_MARKER'), 'rebuilt program A embeds the new chunk');

		draw(renderer, contextA);
		draw(renderer, contextB);
		const lastDraws = records.filter(r => r.op === 'draw').slice(-2);
		check(lastDraws.every(r => r.program === newA.program.id || r.program === newB.program.id), 'retried programs draw after the fix');
	}
});

cases.push({
	group: 'transaction',
	name: 'missing include throws a locatable diagnostic and leaves state intact',
	run(check) {
		const { renderer, records } = createRenderer();
		installChunks(renderer, chunksInitial);

		const material = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const context = createRenderable(material);
		buildProgramFor(renderer, context, material);

		const program = currentProgram(renderer, material);
		const linksBefore = opCount(records, 'link');
		const deletesBefore = opCount(records, 'deleteProgram');

		let error = null;
		try {
			renderer.replaceShaderChunks({ reload_leaf_a: '#include <missing_chunk_here>' });
		} catch (e) {
			error = e;
		}

		check(error instanceof Error, 'a missing include must throw');
		check(error.message.includes('missing_chunk_here'), 'diagnostic must name the missing chunk');
		check(/line\s+\d+/.test(error.message), 'diagnostic must include a line number');
		check(opCount(records, 'link') === linksBefore, 'no GL link should occur for a missing include');
		check(opCount(records, 'deleteProgram') === deletesBefore, 'no program should be destroyed for a missing include');
		check(currentProgram(renderer, material) === program && program.program !== undefined, 'old program survives');

		draw(renderer, context);
		check(records.filter(r => r.op === 'draw').length > 0, 'old program still draws');

		// A valid retry works.
		const good = renderer.replaceShaderChunks({ reload_leaf_a: '#define RETRY_OK 1' });
		check(good.updatedPrograms === 1, 'valid retry rebuilds the program');
	}
});

cases.push({
	group: 'transaction',
	name: 'circular include throws a locatable diagnostic and keeps old programs',
	run(check) {
		const { renderer, records } = createRenderer();
		installChunks(renderer, chunksInitial);

		const material = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const context = createRenderable(material);
		buildProgramFor(renderer, context, material);

		const program = currentProgram(renderer, material);
		const linksBefore = opCount(records, 'link');

		let error = null;
		try {
			renderer.replaceShaderChunks({
				reload_leaf_a: '#include <cycle_x>',
				cycle_x: '#include <cycle_y>',
				cycle_y: '#include <cycle_x>'
			});
		} catch (e) {
			error = e;
		}

		check(error instanceof Error, 'a circular include must throw');
		check(/circular/i.test(error.message), 'diagnostic must mention the cycle');
		check(error.message.includes('cycle_x') && error.message.includes('cycle_y'), 'diagnostic must name the cycle members');
		check(opCount(records, 'link') === linksBefore, 'no GL link should occur for a circular include');
		check(currentProgram(renderer, material) === program, 'old program must remain current');
		check(program.program !== undefined, 'old GL program must remain alive');

		draw(renderer, context);
		check(records.filter(r => r.op === 'draw').length > 0, 'old program still draws after the circular include error');
	}
});

cases.push({
	group: 'transaction',
	name: 'uninitialized renderer and in-progress rendering are rejected explicitly',
	run(check) {
		const uninitialized = new WebGLRenderer();
		let initError = null;
		try {
			uninitialized.replaceShaderChunks({ reload_leaf_a: '#define X 1' });
		} catch (e) {
			initError = e;
		}
		check(initError instanceof Error && /not initialized/i.test(initError.message), 'uninitialized renderer must throw a clear error');

		const { renderer } = createRenderer();
		const material = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const context = createRenderable(material);

		renderer.beginRender(context.renderTarget);
		let renderError = null;
		try {
			renderer.replaceShaderChunks({ reload_leaf_a: '#define X 1' });
		} catch (e) {
			renderError = e;
		}
		renderer.endRender();

		check(renderError instanceof Error && /rendering/i.test(renderError.message), 'in-progress rendering must be rejected');
	}
});

cases.push({
	group: 'transaction',
	name: 'shared program reference counts and program lists stay consistent across replacement and dispose',
	run(check) {
		const { renderer, records } = createRenderer();
		installChunks(renderer, chunksInitial);

		const materialA = createMaterial({ name: 'shared', vertexShader: baseVertex, fragmentShader: baseFragment });
		const materialB = createMaterial({ name: 'shared', vertexShader: baseVertex, fragmentShader: baseFragment });
		const contextA = createRenderable(materialA);
		const contextB = createRenderable(materialB);
		buildProgramFor(renderer, contextA, materialA);
		buildProgramFor(renderer, contextB, materialB);

		const shared = currentProgram(renderer, materialA);
		check(currentProgram(renderer, materialB) === shared, 'materials with identical code share one program');
		check(renderer.gpuMemory.programs === 1, 'shared program occupies one GPU program slot');
		check(renderer._programs._programs.length === 1, 'one resident program before replacement');

		const result = renderer.replaceShaderChunks({ reload_leaf_a: '#define SHARED_RELOAD 1' });
		check(result.updatedPrograms === 1, 'shared program is replaced once, not once per material');

		const updated = currentProgram(renderer, materialA);
		check(currentProgram(renderer, materialB) === updated, 'both materials now point to the same new program');
		check(updated !== shared, 'program identity changed');
		check(renderer._programs._programs.length === 1, 'exactly one resident program after replacement');
		check(renderer.gpuMemory.programs === 1, 'GPU program count remains one');
		check(shared.program === undefined, 'old shared program released once');

		// Dispose one material: shared program must survive for the other.
		materialA.dispose();
		check(renderer.gpuMemory.programs === 1, 'shared program survives disposing one material');
		check(updated.program !== undefined, 'shared program GL object still alive');

		materialB.dispose();
		check(renderer.gpuMemory.programs === 0, 'last reference releases the shared program');
		check(updated.program === undefined, 'shared program GL object released with last reference');
		check(opCount(records, 'deleteProgram') === 2, 'old program and new program each deleted once');
	}
});

cases.push({
	group: 'transaction',
	name: 'maxMaterialPrograms eviction still releases exactly once after replacement',
	run(check) {
		const { renderer, records } = createRenderer();
		installChunks(renderer, chunksInitial);

		renderer.shaderCompileOptions.maxMaterialPrograms = 3;

		const material = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const context = createRenderable(material);
		buildProgramFor(renderer, context, material);

		renderer.replaceShaderChunks({ reload_leaf_a: '#define EVICT_AFTER 1' });
		const afterReplace = currentProgram(renderer, material);

		const deletesBefore = opCount(records, 'deleteProgram');

		// Create more variants than the cache holds so LRU eviction kicks in.
		for (let i = 0; i < 5; i++) {
			material.defines = { TAG: 'A', VARIANT: i };
			material.needsUpdate = true;
			buildProgramFor(renderer, context, material);
		}

		const props = getMaterialProperties(renderer, material);
		check(props.programList.length === 3, 'material program list is capped by maxMaterialPrograms');
		check(opCount(records, 'deleteProgram') > deletesBefore, 'evicted variants are released');

		// Program count tracks only live resident programs.
		const live = new Set(props.programList);
		check(renderer.gpuMemory.programs === live.size, 'GPU program count equals the number of live resident variants');
		check(!live.has(afterReplace) || afterReplace.usedTimes > 0, 'any surviving program has a positive reference count');

		material.dispose();
		check(renderer.gpuMemory.programs === 0, 'disposing the material releases every remaining variant');
	}
});

// --- rebinding -------------------------------------------------------------

cases.push({
	group: 'rebinding',
	name: 'next draw rebinds the new program with its own uniform, attribute and VAO locations',
	run(check) {
		const { renderer, gl, records } = createRenderer();
		installChunks(renderer, chunksInitial);

		const material = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const geometry = createGeometry();
		const context = createRenderable(material, geometry);
		const renderItem = makeRenderItem(context);
		buildProgramFor(renderer, context, material);

		const oldProgram = currentProgram(renderer, material);
		const oldProgramId = oldProgram.program.id;
		const oldLocation = oldProgram.getAttributes().a_Position.location;
		const oldVaos = geometry[renderer._vertexArrayBindings._key]._vaos;
		const oldVaoId = oldVaos[oldProgram.id].object.id;

		// Capture the records produced by the first build; the draw count baseline for
		// post-replacement rebinding is taken after that setup.
		const drawCountBefore = opCount(records, 'draw');

		// Simulate a device relayout: the rebuilt program reflects a different attribute slot.
		gl.attributeLocation = oldLocation + 3;

		const result = renderer.replaceShaderChunks({ reload_leaf_a: '#define REBIND 1' });
		check(result.updatedPrograms === 1, 'replacement rebuilds the program');

		const newProgram = currentProgram(renderer, material);
		const newLocation = newProgram.getAttributes().a_Position.location;
		check(newProgram !== oldProgram, 'material points at a new program object');
		check(newProgram.program.id !== oldProgramId, 'new GL program has a different identity');
		check(newLocation === oldLocation + 3, 'new program reflects the new attribute location');

		// Draw in the next pass; state and material caches from the previous frame must not skip the rebind.
		const rebindStart = records.length;
		draw(renderer, context);

		const tail = records.slice(rebindStart);
		const programBinds = tail.filter(r => r.op === 'program');
		const attributeSets = tail.filter(r => r.op === 'attribute');
		const uniforms = tail.filter(r => r.op === 'uniform' && r.name === 'u_Tint');
		const draws = tail.filter(r => r.op === 'draw');

		check(programBinds.some(r => r.program === newProgram.program.id), 'draw must bind the new GL program');
		check(attributeSets.length > 0 && attributeSets.every(r => r.location === newLocation), 'VAO attributes use the new attribute location');
		check(attributeSets.every(r => r.vao !== oldVaoId), 'a fresh VAO is used, not the old one');
		check(uniforms.length > 0 && uniforms.every(r => r.program === newProgram.program.id), 'uniforms target the new program');
		check(!tail.some(r => r.op === 'uniform' && r.program === oldProgramId), 'no uniform upload targets the old program');
		check(draws.length === 1 && draws[0].program === newProgram.program.id, 'the draw uses the new program');
		check(draws[0].vao !== oldVaoId, 'draw is bound to the new VAO');

		// Old VAO is released exactly once with its program.
		const oldVaoDeletes = records.filter(r => r.op === 'deleteVAO' && r.vao === oldVaoId);
		check(oldVaoDeletes.length === 1, 'old VAO is released exactly once');
	}
});

cases.push({
	group: 'rebinding',
	name: 'multiple objects sharing the material rebind within the same pass',
	run(check) {
		const { renderer, gl, records } = createRenderer();
		installChunks(renderer, chunksInitial);

		const material = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const geometryA = createGeometry();
		const geometryB = createGeometry();
		const context = createRenderable(material, geometryA);
		buildProgramFor(renderer, context, material);

		// Give the second object the same material but its own geometry.
		const itemA = makeRenderItem(context);
		const itemB = { object: context.mesh, geometry: geometryB, material, group: null };

		gl.attributeLocation = 2;
		renderer.replaceShaderChunks({ reload_leaf_a: '#define SAME_PASS 1' });

		const program = currentProgram(renderer, material);
		const recordStart = records.length;

		renderer.beginRender(context.renderTarget);
		renderer.renderRenderableItem(itemA, context.states, {});
		renderer.renderRenderableItem(itemB, context.states, {});
		renderer.endRender();

		const tail = records.slice(recordStart);
		const draws = tail.filter(r => r.op === 'draw');
		check(draws.length === 2, 'both objects draw in the same pass');
		check(draws.every(r => r.program === program.program.id), 'both draws use the rebuilt program');

		const attributeSets = tail.filter(r => r.op === 'attribute');
		check(attributeSets.length >= 2, 'each geometry binds its own VAO');
		check(attributeSets.every(r => r.location === 2), 'both geometries use the new attribute location');
		check(new Set(attributeSets.map(r => r.vao)).size === 2, 'the two geometries use distinct VAOs');
	}
});

cases.push({
	group: 'rebinding',
	name: 'a second replacement and ordinary variant switching stay correct',
	run(check) {
		const { renderer, gl, records } = createRenderer();
		installChunks(renderer, chunksInitial);

		const material = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const context = createRenderable(material);
		const renderItem = makeRenderItem(context);
		buildProgramFor(renderer, context, material);

		const first = currentProgram(renderer, material);
		gl.attributeLocation = 1;
		check(renderer.replaceShaderChunks({ reload_leaf_a: '#define STEP 1' }).updatedPrograms === 1, 'first replacement rebuilds');
		const second = currentProgram(renderer, material);
		check(second !== first && first.program === undefined, 'first program released after first replacement');

		gl.attributeLocation = 4;
		check(renderer.replaceShaderChunks({ reload_leaf_a: '#define STEP 2' }).updatedPrograms === 1, 'second replacement rebuilds');
		const third = currentProgram(renderer, material);
		check(third !== second && second.program === undefined, 'second program released after second replacement');
		check(third.vshaderSource.includes('STEP 2'), 'third program embeds the second override');
		check(renderer._programs._programs.length === 1, 'still one resident program after two replacements');

		draw(renderer, context);
		const lastDraw = records.filter(r => r.op === 'draw').slice(-1)[0];
		check(lastDraw.program === third.program.id, 'draw uses the latest program');

		// Ordinary variant switching after replacement: a different define must create and
		// then evict normally, without disturbing the current program.
		material.defines = { TAG: 'A', VARIANT: 9 };
		material.needsUpdate = true;
		buildProgramFor(renderer, context, material);
		const variant = currentProgram(renderer, material);
		check(variant !== third, 'a new define creates a different variant program');
		check(variant.vshaderSource.includes('STEP 2'), 'new variant still uses the current override table');
		check(renderer._programs._programs.length === 2, 'two resident variant programs');

		material.dispose();
		check(renderer.gpuMemory.programs === 0, 'all variants released on dispose');
	}
});

cases.push({
	group: 'rebinding',
	name: 'caller material, uniform object, defines and geometry keep their identity',
	run(check) {
		const { renderer } = createRenderer();
		installChunks(renderer, chunksInitial);

		const material = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const geometry = createGeometry();
		const context = createRenderable(material, geometry);
		buildProgramFor(renderer, context, material);

		const uniforms = material.uniforms;
		const defines = material.defines;
		const vertexShader = material.vertexShader;
		const fragmentShader = material.fragmentShader;

		renderer.replaceShaderChunks({ reload_leaf_a: '#define IDENTITY 1' });

		check(material.uniforms === uniforms, 'uniform object identity is preserved');
		check(material.defines === defines, 'defines object identity is preserved');
		check(material.vertexShader === vertexShader, 'vertex shader source object identity is preserved');
		check(material.fragmentShader === fragmentShader, 'fragment shader source object identity is preserved');
		check(context.geometry === geometry, 'geometry identity is preserved');
		check(context.mesh.material === material, 'mesh material reference is preserved');
	}
});

cases.push({
	group: 'rebinding',
	name: 'draw after replacement uses reflected uniform locations from new program',
	run(check) {
		const { renderer, records } = createRenderer();
		installChunks(renderer, chunksInitial);

		const material = createMaterial({ vertexShader: baseVertex, fragmentShader: baseFragment });
		const context = createRenderable(material);
		const renderItem = makeRenderItem(context);
		buildProgramFor(renderer, context, material);

		const oldProgram = currentProgram(renderer, material);
		const oldProgramId = oldProgram.program.id;
		renderer.replaceShaderChunks({ reload_leaf_a: '#define UNIFORM_LOC 1' });
		const newProgram = currentProgram(renderer, material);

		const recordStart = records.length;
		draw(renderer, context);

		const tail = records.slice(recordStart);
		const uniformRecords = tail.filter(r => r.op === 'uniform');
		check(uniformRecords.length > 0, 'uniforms are uploaded after replacement');
		check(uniformRecords.every(r => r.program === newProgram.program.id), 'all uniforms target the new program');
		check(!uniformRecords.some(r => r.program === oldProgramId), 'no uniform targets the old program');

		// The recording device asserts a uniform location belongs to the current program,
		// so drawing through a stale location would already have thrown. Confirm the
		// surviving uniform record carries the new program's location object.
		const tint = newProgram.getUniforms().map.u_Tint;
		check(tint !== undefined && tint.location.program === newProgram.program, 'new program owns its uniform location');
		check(uniformRecords.some(r => r.name === 'u_Tint' && r.program === newProgram.program.id), 'the recorded tint upload belongs to the new program');
	}
});

export default cases;
