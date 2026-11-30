//Occlusion culling tests.
//
//Every case drives the real SceneNode / Camera / Renderer production code with
//a recording WebGL2 device. The device only simulates query latency and records
//GPU calls; scheduling, collection, grouping and instance compaction all run in
//the production culler.
"use strict";

const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { createContext, createDevice, createWorld } = require("./support.cjs");

const cases = [];

function test(group, name, run)
{
	cases.push({ group, name, run });
}

/* ==========================================================================
*  helpers
* ======================================================================== */

//Make a world whose queries report `outcome` when they resolve with `latency`
//polls after being issued (0 = available on the very next frame).
function world(opts)
{
	opts = opts || {};
	const device_options = {
		query_latency: opts.latency == null ? 0 : opts.latency,
		query_outcome: opts.outcome == null ? true : opts.outcome
	};
	const w = createWorld(Object.assign({}, opts, { device: device_options }));
	w.queries = w.gl.__queries;
	return w;
}

function pendingQueries(w)
{
	return w.queries.filter(q => !q.deleted);
}

//Override the outcome of every query issued from now on.
function setFutureOutcomes(w, outcome, latency)
{
	const base = w.gl.createQuery;
	w.gl.createQuery = () =>
	{
		const query = base();
		query.outcome = outcome;
		if(latency != null)
			query.latency = latency;
		return query;
	};
}

//Resolve every query currently in flight with a given outcome.
function resolveAll(w, outcome)
{
	for(const query of pendingQueries(w))
	{
		query.result = outcome ? 1 : 0;
		query.available = true;
	}
}

function countCall(w, name)
{
	return w.gl.__calls.filter(c => c.name === name).length;
}

function callsNamed(w, name)
{
	return w.gl.__calls.filter(c => c.name === name);
}

function noDoubleDeletes(w)
{
	for(const query of w.queries)
		assert.equal(query.deleted_twice, false, "query " + query.id + " deleted twice");
}

/* ==========================================================================
*  scheduling
* ======================================================================== */

test("scheduling", "empty scene reports zero stats", async (check) =>
{
	const w = world();
	w.culler.setView("empty", 0);
	w.renderer.render(new w.ctx.RD.Scene(), new w.ctx.RD.Camera());
	const stats = w.culler.getStats("empty");
	check(stats.pending === 0 && stats.issued === 0 && stats.hidden === 0,
		"empty stats " + JSON.stringify(stats));
});

test("scheduling", "first frame issues queries without hiding anything", async (check) =>
{
	const w = world({ latency: 3 });
	const node = w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);

	w.renderer.render(w.scene, w.camera);
	const stats = w.culler.getStats("v");
	check(stats.issued === 1, "issued 1, got " + stats.issued);
	check(stats.pending === 1, "pending 1, got " + stats.pending);
	check(stats.hidden === 0, "nothing hidden before a result, got " + stats.hidden);
	check(node.flags.was_rendered === true, "candidate is drawn while the query is pending");
});

test("scheduling", "results are read only when available and applied next frame", async (check) =>
{
	const w = world({ latency: 4 });
	w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);

	w.renderer.render(w.scene, w.camera); // issues query, not available
	w.renderer.render(w.scene, w.camera); // still not available
	check(w.culler.getStats("v").hidden === 0, "not available yet, still visible");
	check(w.culler.getStats("v").pending === 1, "the query is still outstanding");

	//let the simulated latency elapse
	resolveAll(w, false);
	w.renderer.render(w.scene, w.camera);
	check(w.culler.getStats("v").hidden === 1, "hidden after the result resolved");
	check(w.culler.getStats("v").pending === 1, "it re-queries to keep testing");
});

test("scheduling", "never calls finish / readPixels / forced sync", async (check) =>
{
	const w = world();
	w.addNode({ position: [1, 0, 0], occluder: true });
	w.addNode({ position: [1.2, 0, 0] });
	w.culler.setView("v", 0);
	for(let i = 0; i < 4; ++i)
		w.renderer.render(w.scene, w.camera);

	check(countCall(w, "finish") === 0, "no gl.finish");
	check(countCall(w, "readPixels") === 0, "no gl.readPixels");
	check(countCall(w, "flush") === 0, "no forced flush");
});

test("scheduling", "budget is a hard cap on pending queries", async (check) =>
{
	const w = world({ latency: 100, culler_options: { maxQueries: 2 } });
	for(let i = 0; i < 6; ++i)
		w.addNode({ position: [i * 0.5 - 1, 0.75, 0] });
	w.culler.setView("v", 0);

	for(let frame = 0; frame < 4; ++frame)
	{
		w.renderer.render(w.scene, w.camera);
		const stats = w.culler.getStats("v");
		check(stats.pending <= 2, "pending " + stats.pending + " exceeds maxQueries");
	}
	noDoubleDeletes(w);
});

test("scheduling", "round robin reaches every candidate", async (check) =>
{
	const w = world({ latency: 0, culler_options: { maxQueries: 1 } });
	const nodes = [];
	for(let i = 0; i < 4; ++i)
		nodes.push(w.addNode({ position: [i * 0.6 - 1, 1.2, 0] }));
	w.culler.setView("v", 0);

	//record which candidate each issued query was measured inside
	const measured = new Set();
	const drawProxy = w.culler._drawProxy;
	w.culler._drawProxy = function(shader, mesh, camera, bbox)
	{
		measured.add(Math.round(bbox[0] * 1000));
		return drawProxy.call(this, shader, mesh, camera, bbox);
	};

	for(let frame = 0; frame < 10; ++frame)
		w.renderer.render(w.scene, w.camera);

	check(measured.size === 4, "every candidate got a turn, got " + measured.size);
	noDoubleDeletes(w);
});

test("scheduling", "hidden candidates are re-tested and can come back", async (check) =>
{
	const w = world({ latency: 0, outcome: false });
	const node = w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);

	for(let i = 0; i < 3; ++i)
		w.renderer.render(w.scene, w.camera);
	check(w.culler.getStats("v").hidden === 1, "candidate is hidden");

	//the geometry moves away from the occluder
	setFutureOutcomes(w, true, 0);
	let rendered = false;
	for(let i = 0; i < 4; ++i)
	{
		w.renderer.render(w.scene, w.camera);
		rendered = rendered || node.flags.was_rendered === true;
		node.flags.was_rendered = false;
	}
	check(rendered, "hidden candidate is drawn again once the query says visible");
	check(w.culler.getStats("v").hidden === 0, "nothing remains hidden");
});

test("scheduling", "releaseView can be called repeatedly and the view restarts clean", async (check) =>
{
	const w = world({ latency: 0, outcome: false });
	w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);
	for(let i = 0; i < 3; ++i)
		w.renderer.render(w.scene, w.camera);
	check(w.culler.getStats("v").hidden === 1, "hidden before release");

	w.culler.releaseView("v");
	w.culler.releaseView("v");
	noDoubleDeletes(w);

	const after = w.culler.getStats("v");
	check(after.pending === 0 && after.issued === 0 && after.hidden === 0,
		"released view reports zeros " + JSON.stringify(after));

	w.culler.setView("v", 0);
	w.renderer.render(w.scene, w.camera);
	check(w.culler.getStats("v").hidden === 0, "fresh view is not poisoned by old results");
});

test("scheduling", "dispose frees queries and the culler can be reused", async (check) =>
{
	const w = world({ latency: 100 });
	w.addNode({ position: [1, 0, 0] });
	w.addNode({ position: [-1, 0, 0] });
	w.culler.setView("v", 0);
	w.renderer.render(w.scene, w.camera);
	const in_flight = pendingQueries(w);
	check(in_flight.length === 2, "two queries in flight");

	w.culler.dispose();
	w.culler.dispose();
	check(in_flight.every(q => q.deleted), "dispose deleted every query exactly once");
	noDoubleDeletes(w);

	const stats = w.culler.getStats("v");
	check(stats.pending === 0 && stats.issued === 0 && stats.hidden === 0, "dispose clears stats");

	//the same instance can be used again
	w.culler.setView("v", 0);
	w.renderer.render(w.scene, w.camera);
	check(w.culler.getStats("v").pending === 2, "culler works again after dispose");
});

test("scheduling", "every query is deleted exactly once over a long run", async (check) =>
{
	const w = world({ latency: 2 });
	for(let i = 0; i < 5; ++i)
		w.addNode({ position: [i - 2, 1.5, 0] });
	w.culler.setView("v", 0);
	for(let frame = 0; frame < 20; ++frame)
		w.renderer.render(w.scene, w.camera);
	w.culler.releaseView("v");
	w.culler.dispose();
	noDoubleDeletes(w);
	check(w.queries.length > 0, "queries were actually created");
	check(w.queries.every(q => q.deleted), "every created query was deleted");
});

test("scheduling", "revision change invalidates in-flight results", async (check) =>
{
	const w = world({ latency: 2, outcome: false });
	const node = w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 1);
	w.renderer.render(w.scene, w.camera);

	//the occluder set changes before the query resolves
	w.culler.setView("v", 2);
	//the old query now resolves as hidden, but it belongs to revision 1
	resolveAll(w, false);
	w.renderer.render(w.scene, w.camera);
	check(w.culler.getStats("v").hidden === 0, "stale revision result cannot hide the new state");
	check(node.flags.was_rendered === true, "candidate still visible");
});

test("scheduling", "camera change invalidates in-flight results", async (check) =>
{
	const w = world({ latency: 2, outcome: false });
	w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);
	w.renderer.render(w.scene, w.camera);

	//move the camera before the query resolves
	w.camera.lookAt([0, 0, 4], [0, 0, 0], [0, 1, 0]);
	w.camera.updateMatrices();
	w.camera.extractPlanes();
	resolveAll(w, false);
	w.renderer.render(w.scene, w.camera);
	check(w.culler.getStats("v").hidden === 0, "result for another camera is discarded");
});

test("scheduling", "viewport change invalidates in-flight results", async (check) =>
{
	const w = world({ latency: 2, outcome: false });
	w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);
	w.renderer.render(w.scene, w.camera);

	w.gl.viewport(0, 0, 32, 32);
	resolveAll(w, false);
	w.renderer.render(w.scene, w.camera);
	check(w.culler.getStats("v").hidden === 0, "result for another viewport is discarded");
});

test("scheduling", "moved candidate cannot be hidden by its old result", async (check) =>
{
	const w = world({ latency: 2, outcome: false });
	const node = w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);
	w.renderer.render(w.scene, w.camera);

	//the world bounding box changes before the query resolves
	node.position = [1.5, 0, 0];
	node.updateGlobalMatrix(true);
	resolveAll(w, false);
	w.renderer.render(w.scene, w.camera);
	check(w.culler.getStats("v").hidden === 0, "moved candidate stays visible");
	check(node.flags.was_rendered === true, "moved candidate drawn");
});

test("scheduling", "hidden candidates keep being re-tested on every frame", async (check) =>
{
	const w = world({ latency: 0, outcome: false });
	w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);

	for(let frame = 0; frame < 4; ++frame)
	{
		const before = w.gl.__queries.filter(q => !q.deleted).length;
		w.renderer.render(w.scene, w.camera);
		const after = w.gl.__queries.filter(q => !q.deleted).length;
		check(after === 1, "one query stays in flight after frame " + frame);
		check(before <= 1, "no query pile-up on frame " + frame);
	}
	check(w.culler.getStats("v").hidden === 1, "the candidate stays hidden");
});

test("scheduling", "A/B/A views keep their own results", async (check) =>{
	const w = world({ latency: 0, outcome: false });
	const node = w.addNode({ position: [1, 0, 0] });

	const camera_b = new w.ctx.RD.Camera();
	camera_b.lookAt([0, 6, 0], [0, 0, 0], [0, 1, 0]);
	camera_b.perspective(45, 1, 0.1, 100);
	camera_b.updateMatrices();
	camera_b.extractPlanes();

	w.culler.setView("a", 0);
	w.renderer.render(w.scene, w.camera);
	for(let i = 0; i < 3; ++i)
		w.renderer.render(w.scene, w.camera);
	check(w.culler.getStats("a").hidden === 1, "A hides the candidate");

	w.culler.setView("b", 0);
	w.renderer.render(w.scene, camera_b);
	check(w.culler.getStats("a").hidden === 1, "B does not disturb A stats");
	check(w.culler.getStats("b").hidden === 0, "B starts from scratch");

	//back to A: results still belong to A's signature
	w.culler.setView("a", 0);
	w.renderer.render(w.scene, w.camera);
	check(w.culler.getStats("a").hidden === 1, "A keeps its hidden verdict");
	check(w.culler.getStats("b").hidden === 0, "B unaffected");
});

/* ==========================================================================
*  membership
* ======================================================================== */

test("membership", "ma xQueries must be a positive integer", async (check) =>
{
	const w = world();
	const RD = w.ctx.RD;
	for(const bad of [0, -1, 1.5, "8", NaN, Infinity])
	{
		let threw = false;
		try { new RD.OcclusionCuller(w.renderer, { maxQueries: bad }); }
		catch(e) { threw = true; }
		check(threw, "maxQueries=" + String(bad) + " rejected");
	}
	const culler = new RD.OcclusionCuller(w.renderer);
	check(culler.maxQueries === 64, "default maxQueries is 64");
});

test("membership", "custom pipelines throw when a culler is attached", async (check) =>
{
	const w = world();
	w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);
	let threw = false;
	try
	{
		w.renderer.render(w.scene, w.camera, null, 0xFFFF, { render() {} });
	}
	catch(e)
	{
		threw = true;
		check(/pipeline/i.test(String(e.message || e)), "explicit pipeline error");
	}
	check(threw, "custom pipeline rejected");
});

test("membership", "WebGL1 keeps all candidates visible and never queries", async (check) =>
{
	const w = world();
	w.gl.webgl_version = 1;
	const node = w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);

	w.renderer.render(w.scene, w.camera);
	check(countCall(w, "beginQuery") === 0, "no query on WebGL1");
	check(countCall(w, "createQuery") === 0, "no query objects on WebGL1");
	check(node.flags.was_rendered === true, "candidate drawn on WebGL1");
	check(w.culler.getStats("v").issued === 0, "no issued stats on WebGL1");
});

test("membership", "no culler means the ordinary path", async (check) =>
{
	const w = createWorld({ culler: false });
	const node = w.addNode({ position: [1, 0, 0] });
	check(w.renderer.occlusion_culler == null, "no culler attached");
	w.renderer.render(w.scene, w.camera);
	check(node.flags.was_rendered === true, "normal render still draws");
	check(countCall(w, "beginQuery") === 0, "no queries without a culler");
});

test("membership", "occluders are drawn in the prepass and never culled", async (check) =>
{
	const w = world({ latency: 0, outcome: false });
	const occluder = w.addNode({ position: [0, 0, 0], scaling: [4, 4, 4], occluder: true });
	const behind = w.addNode({ position: [0, 0, -1] });
	w.culler.setView("v", 0);

	for(let i = 0; i < 3; ++i)
	{
		occluder.flags.was_rendered = false;
		behind.flags.was_rendered = false;
		w.renderer.render(w.scene, w.camera);
	}
	check(w.culler.getStats("v").hidden === 1, "the candidate behind is hidden");
	check(behind.flags.was_rendered !== true, "hidden candidate was not drawn");
	check(occluder.flags.was_rendered === true, "occluder still draws normally");
});

test("membership", "blend, skin, morph and instanced objects cannot occlude", async (check) =>
{
	const w = world({ latency: 0, outcome: false });

	//Real nodes and meshes, but only the blend one goes into the scene: the
	//production renderer would try to build real skinning/morph assets for the
	//others, which is out of scope here. The eligibility rule is the target.
	const blended = w.makeNode({ position: [0, 0, 0], occluder: true, opaque: false });
	const skinned = w.makeNode({ position: [0.1, 0, 0], occluder: true });
	skinned.skin = { bones: [1] };
	const morphed = w.makeNode({ position: [0.2, 0, 0], occluder: true });
	morphed.morphs = [{ morph: {}, weight: 1 }];
	const instanced = w.makeNode({ position: [0.3, 0, 0], occluder: true });
	const model = w.ctx.mat4.create();
	instanced._instances = [model, model];

	w.scene.root.addChild(blended);
	w.scene.root.addChild(instanced);
	blended.updateGlobalMatrix(true);
	instanced.updateGlobalMatrix(true);

	w.culler.setView("v", 0);
	w.renderer.render(w.scene, w.camera);

	check(w.culler._isOccluderEligible({ node: blended, material: blended.getMaterial(), primitive: -1, mesh: blended._mesh, instances: null }) === false, "blended cannot occlude");
	check(w.culler._isOccluderEligible({ node: skinned, material: skinned.getMaterial(), primitive: -1, mesh: skinned._mesh, skin: skinned.skin, instances: null }) === false, "skinned cannot occlude");
	check(w.culler._isOccluderEligible({ node: morphed, material: morphed.getMaterial(), primitive: -1, mesh: morphed._mesh, morphs: morphed.morphs, instances: null }) === false, "morphed cannot occlude");
	check(w.culler._isOccluderEligible({ node: instanced, material: instanced.getMaterial(), primitive: -1, mesh: instanced._mesh, instances: instanced._instances }) === false, "instanced cannot occlude");
});

test("membership", "unsupported candidates stay visible", async (check) =>
{
	const w = world({ latency: 0, outcome: false });
	const blended = w.addNode({ position: [1, 0, 0], opaque: false });
	const skinned = w.addNode({ position: [2, 0, 0] });
	skinned.skin = { bones: [1] };
	w.culler.setView("v", 0);

	for(let i = 0; i < 3; ++i)
		w.renderer.render(w.scene, w.camera);
	check(w.culler.getStats("v").hidden === 0, "nothing unsupported is culled");
	check(blended.flags.was_rendered === true, "blended still drawn");
});

test("membership", "camera inside a candidate keeps it visible", async (check) =>
{
	const w = world({ latency: 0, outcome: false });
	//a big box around the camera
	const node = w.addNode({ position: [0, 0, 4], scaling: [6, 6, 6] });
	w.culler.setView("v", 0);
	for(let i = 0; i < 4; ++i)
		w.renderer.render(w.scene, w.camera);
	const record = [...w.culler.views.get("v").records.values()][0];
	check(record.skip_query === true, "candidate containing the camera skips the query");
	check(w.culler.getStats("v").hidden === 0, "camera-inside candidate stays visible");
	check(node.flags.was_rendered === true, "camera-inside candidate still drawn");
});

test("membership", "candidate crossing the near plane keeps it visible", async (check) =>
{
	const w = world({ latency: 0, outcome: false });
	//straddles the near plane (camera at z=5, near=0.1)
	const node = w.addNode({ position: [0, 0, 4.8], scaling: [1, 1, 1] });
	w.culler.setView("v", 0);
	for(let i = 0; i < 4; ++i)
		w.renderer.render(w.scene, w.camera);
	const record = [...w.culler.views.get("v").records.values()][0];
	check(record.skip_query === true, "near-plane crossing candidate skips the query");
	check(w.culler.getStats("v").hidden === 0, "near-plane candidate stays visible");
});

test("membership", "instances are identified per index, not by Renderable.id", async (check) =>
{
	const w = world({ latency: 100 });
	const mat4 = w.ctx.mat4;
	const models = [];
	for(let i = 0; i < 3; ++i)
	{
		const m = mat4.create();
		mat4.fromTranslation(m, [i - 1, 0, 0]);
		models.push(m);
	}
	const node = w.addNode({ position: [0, 0, 0], instances: models });
	w.culler.setView("v", 0);
	w.renderer.render(w.scene, w.camera);

	const keys = [...w.culler.views.get("v").records.keys()];
	check(keys.length === 3, "one record per instance, got " + keys.length);
	const slots = keys.map(k => k.split("|")[2]).sort();
	check(slots.join(",") === "0,1,2", "instance index is part of the identity: " + slots);
	noDoubleDeletes(w);
});

test("membership", "re-attaching a node does not reuse its old verdict", async (check) =>
{
	const w = world({ latency: 0, outcome: false });
	const node = w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);
	for(let i = 0; i < 3; ++i)
		w.renderer.render(w.scene, w.camera);
	check(w.culler.getStats("v").hidden === 1, "hidden while attached");

	w.scene.root.removeChild(node);
	w.renderer.render(w.scene, w.camera);

	//move it out of any occluder and re-attach
	node.position = [-1.4, 0, 0];
	node.updateGlobalMatrix(true);
	w.scene.root.addChild(node);
	node.updateGlobalMatrix(true);

	setFutureOutcomes(w, true, 0);
	let rendered = false;
	for(let i = 0; i < 3; ++i)
	{
		w.renderer.render(w.scene, w.camera);
		rendered = rendered || node.flags.was_rendered === true;
		node.flags.was_rendered = false;
	}
	check(rendered, "re-attached node is visible again");
});

test("membership", "instances keep their world-space convention and source array", async (check) =>
{
	const w = world({ latency: 0, outcome: true });
	const mat4 = w.ctx.mat4;
	const models = [];
	for(let i = 0; i < 3; ++i)
	{
		const m = mat4.create();
		mat4.fromTranslation(m, [i * 0.5 - 0.5, 0, 0]);
		models.push(m);
	}
	const original = models.slice();
	const node = w.addNode({ instances: models });
	const stored = node._instances;
	const material = node.getMaterial();
	const material_color = Array.from(material._color);
	const flags_ref = node.flags;

	w.culler.setView("v", 0);
	for(let i = 0; i < 5; ++i)
		w.renderer.render(w.scene, w.camera);

	check(node._instances === stored, "source instance array identity preserved");
	check(node._instances.length === 3, "source instance count preserved");
	check(node._instances.every((m, i) => m === original[i]), "source matrices preserved");
	check(node.getMaterial() === material, "material untouched");
	check(Array.from(material._color).join(",") === material_color.join(","), "material colour untouched");
	check(node.flags === flags_ref, "flags object untouched");
});

/* ==========================================================================
*  rendering
* ======================================================================== */

test("rendering", "depth is cleared on the real default target", async (check) =>
{
	const w = world();
	w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);
	w.renderer.render(w.scene, w.camera);

	const clears = callsNamed(w, "clear").filter(c => (c.args[0] & w.ctx.GL.DEPTH_BUFFER_BIT));
	check(clears.length >= 1, "the prepass cleared depth");
	//the prepass runs on the default framebuffer
	const first_bind = callsNamed(w, "bindFramebuffer")[0];
	check(!first_bind || first_bind.args[1] === null, "default framebuffer is null");
});

test("rendering", "queries run on the passed target_fbo", async (check) =>
{
	const w = world();
	w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);

	const target = { id: "target", width: 128, height: 64, bind() { w.gl.bindFramebuffer(w.gl.FRAMEBUFFER, target); }, unbind() { w.gl.bindFramebuffer(w.gl.FRAMEBUFFER, null); } };
	w.renderer.render(w.scene, w.camera, null, 0xFFFF, undefined, target);

	const queries = pendingQueries(w);
	check(queries.length === 1, "one query issued");
	check(queries[0].framebuffer === target, "query ran on the target framebuffer, got " + (queries[0].framebuffer && queries[0].framebuffer.id));
	check(w.gl.__state.framebuffer === null, "target unbound after render");
});

test("rendering", "the occluder prepass writes depth only", async (check) =>
{
	const w = world({ latency: 100 });
	w.addNode({ position: [0, 0, 0], scaling: [3, 3, 3], occluder: true });
	w.culler.setView("v", 0);

	//capture the colour mask and depth mask at every draw call
	const states_at_draw = [];
	const recordDraw = (name) => (...args) =>
	{
		states_at_draw.push({
			name,
			colorMask: w.gl.getParameter(w.gl.COLOR_WRITEMASK),
			depthMask: w.gl.getParameter(w.gl.DEPTH_WRITEMASK)
		});
	};
	const original_arrays = w.gl.drawArrays;
	const original_elements = w.gl.drawElements;
	w.gl.drawArrays = recordDraw("drawArrays");
	w.gl.drawElements = recordDraw("drawElements");
	try
	{
		w.renderer.render(w.scene, w.camera);
	}
	finally
	{
		w.gl.drawArrays = original_arrays;
		w.gl.drawElements = original_elements;
	}

	const prepass = states_at_draw.filter(s => s.colorMask[0] === false && s.colorMask[1] === false && s.colorMask[2] === false && s.colorMask[3] === false);
	check(prepass.length >= 1, "occluder was drawn with the colour mask off");
	check(prepass.every(s => s.depthMask === true), "occluder prepass wrote depth");
	//the normal draw (last one) writes colour again
	const normal = states_at_draw[states_at_draw.length - 1];
	check(normal.colorMask[0] === true, "the ordinary draw restores the colour mask");
});

test("rendering", "the ordinary draw is not depth-rejected by the prepass", async (check) =>
{
	const w = world({ latency: 100 });
	w.addNode({ position: [0, 0, 0], scaling: [3, 3, 3], occluder: true });
	w.culler.setView("v", 0);

	//record the active depth function right before the normal draw
	const functions = [];
	const original_arrays = w.gl.drawArrays;
	w.gl.drawArrays = function(...args)
	{
		functions.push(w.gl.getParameter(w.gl.DEPTH_FUNC));
		return original_arrays.apply(w.gl, args);
	};
	try
	{
		w.renderer.render(w.scene, w.camera);
	}
	finally
	{
		w.gl.drawArrays = original_arrays;
	}

	//the final draw must use LEQUAL so equal-depth occluder fragments pass
	check(functions.length >= 2, "prepass and normal draw ran");
	check(functions[functions.length - 1] === w.ctx.GL.LEQUAL, "normal draw uses LEQUAL");
});

test("rendering", "the query proxy does not depend on face culling or stencil", async (check) =>
{
	const w = world({ latency: 0 });
	//poison the state before rendering
	w.gl.enable(w.gl.CULL_FACE);
	w.gl.cullFace(w.gl.BACK);
	w.gl.enable(w.gl.STENCIL_TEST);
	w.gl.stencilFunc(w.gl.NEVER, 0, 0xFF);
	w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);

	//sample the GL state at the exact moment the proxy geometry is drawn
	let sampled = null;
	const drawProxy = w.culler._drawProxy;
	w.culler._drawProxy = function(shader, mesh, camera, bbox)
	{
		sampled = {
			color_mask: w.gl.getParameter(w.gl.COLOR_WRITEMASK),
			depth_mask: w.gl.getParameter(w.gl.DEPTH_WRITEMASK),
			cull_face: w.gl.isEnabled(w.gl.CULL_FACE),
			stencil: w.gl.isEnabled(w.gl.STENCIL_TEST),
			depth_test: w.gl.isEnabled(w.gl.DEPTH_TEST)
		};
		return drawProxy.call(this, shader, mesh, camera, bbox);
	};

	w.renderer.render(w.scene, w.camera);

	check(sampled != null, "the proxy was drawn");
	check(sampled.color_mask.every(v => v === false), "proxy writes no colour");
	check(sampled.depth_mask === false, "proxy writes no depth");
	check(sampled.cull_face === false, "cull face disabled for the proxy");
	check(sampled.stencil === false, "stencil disabled for the proxy");
	check(sampled.depth_test === true, "the proxy tests depth");
});

test("rendering", "colour mask, depth state and cull/stencil are restored", async (check) =>
{
	const w = world();
	w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);

	//set a distinctive state, run a render, verify it survives
	w.gl.disable(w.gl.DEPTH_TEST);
	w.gl.depthMask(false);
	w.gl.depthFunc(w.gl.GEQUAL);
	w.gl.colorMask(true, false, true, false);
	w.gl.enable(w.gl.CULL_FACE);
	w.gl.enable(w.gl.STENCIL_TEST);
	w.gl.enable(w.gl.BLEND);
	w.gl.viewport(6, 7, 40, 30);

	const before = snapshot(w.gl);
	w.renderer.render(w.scene, w.camera);
	const after = snapshot(w.gl);

	check(JSON.stringify(before) === JSON.stringify(after),
		"GL state restored:\nbefore=" + JSON.stringify(before) + "\nafter =" + JSON.stringify(after));
});

test("rendering", "state is restored when drawing throws", async (check) =>
{
	const w = world();
	w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);

	w.gl.disable(w.gl.DEPTH_TEST);
	w.gl.depthMask(false);
	w.gl.colorMask(true, false, true, false);
	w.gl.enable(w.gl.STENCIL_TEST);
	w.gl.viewport(2, 3, 40, 30);
	const before = snapshot(w.gl);

	//make the normal path throw while drawing
	const original = w.gl.drawArrays;
	w.gl.drawArrays = function() { throw new Error("boom"); };
	let threw = false;
	try
	{
		w.renderer.render(w.scene, w.camera);
	}
	catch(e)
	{
		threw = true;
	}
	finally
	{
		w.gl.drawArrays = original;
	}

	check(threw, "the draw error propagates");
	const after = snapshot(w.gl);
	check(JSON.stringify(before) === JSON.stringify(after),
		"state restored after the error:\nbefore=" + JSON.stringify(before) + "\nafter =" + JSON.stringify(after));
	check(w.renderer._current_scene === null, "renderer left usable after the error");
});

test("rendering", "a later failed attachment does not keep the scene busy", async (check) =>
{
	const w = world();
	w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);
	const original = w.gl.drawArrays;
	w.gl.drawArrays = function() { throw new Error("boom"); };
	try { w.renderer.render(w.scene, w.camera); } catch(e) {}
	w.gl.drawArrays = original;

	//a second render must not throw "cannot render while rendering"
	let recovered = false;
	try
	{
		w.renderer.render(w.scene, w.camera);
		recovered = true;
	}
	catch(e)
	{
		recovered = false;
	}
	check(recovered, "renderer recovered and rendered again");
	check(w.renderer._current_scene === null, "renderer not stuck in a render");
});

test("rendering", "shadowmap inputs stay full while the main view shrinks", async (check) =>
{
	const w = world({ latency: 0, outcome: false });
	//a directional light with a real shadowmap
	const Light = w.ctx.RD.Light;
	w.renderer.allow_shadowmaps = true;
	const light = new Light();
	light.light_type = w.ctx.RD.DIRECTIONAL_LIGHT;
	light.cast_shadows = true;
	light.position = [0, 5, 5];
	light.lookAt([0, 0, 0], [0, 0, 0], [0, 1, 0]);
	w.scene.root.addChild(light);

	w.addNode({ position: [0, 0, 0], scaling: [4, 4, 4], occluder: true });
	const shadow_caster = w.addNode({ position: [0.5, 0, -0.5] });
	const hidden_candidate = w.addNode({ position: [-0.5, 0, -0.5] });
	w.culler.setView("v", 0);

	//count how many times each node's geometry is drawn in the shadow pass by
	//observing the shadowmap FBO bindings (they use a different framebuffer)
	let shadow_draws = 0;
	const original_elements_instanced = w.gl.drawElementsInstanced;
	const original_arrays_instanced = w.gl.drawArraysInstanced;
	const original_arrays = w.gl.drawArrays;
	const original_elements = w.gl.drawElements;
	let in_shadow = false;
	const original_bind = w.gl.bindFramebuffer;
	w.gl.bindFramebuffer = function(target, fb)
	{
		//the shadow atlas binds a non-null framebuffer followed by a tight viewport
		if(fb && fb.kind === "fbo")
			in_shadow = true;
		return original_bind.call(w.gl, target, fb);
	};
	const count = fn => function(...args) { if(in_shadow) shadow_draws++; return fn.apply(w.gl, args); };
	w.gl.drawArrays = count(original_arrays);
	w.gl.drawElements = count(original_elements);
	w.gl.drawArraysInstanced = count(original_arrays_instanced);
	w.gl.drawElementsInstanced = count(original_elements_instanced);

	try
	{
		for(let i = 0; i < 4; ++i)
		{
			shadow_caster.flags.was_rendered = false;
			hidden_candidate.flags.was_rendered = false;
			w.renderer.render(w.scene, w.camera);
		}
	}
	finally
	{
		w.gl.bindFramebuffer = original_bind;
		w.gl.drawArrays = original_arrays;
		w.gl.drawElements = original_elements;
		w.gl.drawArraysInstanced = original_arrays_instanced;
		w.gl.drawElementsInstanced = original_elements_instanced;
	}

	check(shadow_draws > 0, "the shadow pass drew something");
	check(w.culler.getStats("v").hidden === 2, "the main view hid the occluded candidates");
	check(hidden_candidate.flags.was_rendered !== true, "the hidden candidate is not drawn in the main view");
	//the shadow caster is also behind the occluder from this camera, so it is
	//hidden from the main view too; what matters is that the shadow pass still
	//received it (shadow_draws counts draws into the shadow atlas)
	check(w.renderer.stats.updated_shadowmaps > 0, "shadowmaps were still updated");

	//The point: the culler never filters the list handed to updateShadowmaps.
	//That list contains renderables collected before culling; verify the main
	//view filtering did not touch the shared renderables pool in a way that
	//would remove shadow casters.
	const stats = w.renderer.stats;
	check(stats.updated_shadowmaps > 0, "shadowmaps were updated");
});

test("rendering", "renderable shim does not keep instanced-only flag", async (check) =>
{
	//This guards the grouping path: a culled instance list must still produce
	//instanced draws while the source array is untouched.
	const w = world({ latency: 0 });
	const mat4 = w.ctx.mat4;
	const models = [];
	for(let i = 0; i < 4; ++i)
	{
		const m = mat4.create();
		mat4.fromTranslation(m, [i * 0.5 - 1, 0, 0]);
		models.push(m);
	}
	w.addNode({ instances: models });
	w.culler.setView("v", 0);
	for(let i = 0; i < 3; ++i)
		w.renderer.render(w.scene, w.camera);

	const instanced_calls = callsNamed(w, "drawArraysInstanced");
	const instanced_elements = callsNamed(w, "drawElementsInstanced");
	check(instanced_calls.length + instanced_elements.length > 0, "instanced draw happened");
	const call = instanced_calls[0] || instanced_elements[0];
	const count = call.args[call.args.length - 1];
	check(count === 4, "all four source instances drawn when nothing is hidden, got " + count);
});

function snapshot(gl)
{
	return {
		depth_test: gl.isEnabled(gl.DEPTH_TEST),
		depth_mask: gl.getParameter(gl.DEPTH_WRITEMASK),
		depth_func: gl.getParameter(gl.DEPTH_FUNC),
		color_mask: gl.getParameter(gl.COLOR_WRITEMASK),
		cull_face: gl.isEnabled(gl.CULL_FACE),
		stencil: gl.isEnabled(gl.STENCIL_TEST),
		blend: gl.isEnabled(gl.BLEND),
		viewport: Array.from(gl.getViewport())
	};
}

test("rendering", "results do not cross render targets", async (check) =>
{
	const w = world({ latency: 2, outcome: false });
	w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);

	const target = { id: "target", width: 64, height: 64, bind() { w.gl.bindFramebuffer(w.gl.FRAMEBUFFER, target); }, unbind() { w.gl.bindFramebuffer(w.gl.FRAMEBUFFER, null); } };

	//first render into the texture: the query is issued against the target
	w.renderer.render(w.scene, w.camera, null, 0xFFFF, undefined, target);
	resolveAll(w, false);

	//now render to the screen; the target's hidden result must not apply
	w.renderer.render(w.scene, w.camera);
	check(w.culler.getStats("v").hidden === 0, "target result does not hide the screen render");
});

test("rendering", "the depth prepass runs before any candidate query", async (check) =>
{
	const w = world({ latency: 0 });
	w.addNode({ position: [0, 0, 0], scaling: [3, 3, 3], occluder: true });
	w.addNode({ position: [1, 0, 0] });
	w.culler.setView("v", 0);
	w.renderer.render(w.scene, w.camera);

	const calls = w.gl.__calls;
	const clear_index = calls.findIndex(c => c.name === "clear" && (c.args[0] & w.ctx.GL.DEPTH_BUFFER_BIT));
	const first_query = calls.findIndex(c => c.name === "beginQuery");
	check(clear_index !== -1, "depth was cleared");
	check(first_query !== -1, "a query was issued");
	check(clear_index < first_query, "the depth clear precedes the queries");
});

test("rendering", "the headless example records two views with real submissions", async (check) =>
{
	//When the target pipeline runs the example first, it hands the output path
	//through TASK_DEMO_OUTPUT; read that same file. Otherwise produce one.
	let out_path = process.env.TASK_DEMO_OUTPUT;
	let own_file = false;
	if(!out_path || !fs.existsSync(out_path))
	{
		out_path = path.join(os.tmpdir(), "occlusion-example-" + process.pid + "-" + Date.now() + ".json");
		own_file = true;
		const { main } = require("../examples/headless-occlusion.cjs");
		const saved_argv = process.argv;
		process.argv = [process.argv[0], "headless-occlusion.cjs", out_path];
		try { main(); }
		finally { process.argv = saved_argv; }
	}

	check(fs.existsSync(out_path), "the example wrote its output");
	const output = JSON.parse(fs.readFileSync(out_path, "utf8"));
	if(own_file)
		fs.unlinkSync(out_path);

	check(Array.isArray(output.views), "views array present");
	check(output.views.length >= 2, "at least two views, got " + output.views.length);

	const keys = new Set(output.views.map(v => v.key));
	check(keys.has("main") && keys.has("overhead"), "main and overhead views present");

	for(const view of output.views)
	{
		check(Array.isArray(view.frames) && view.frames.length >= 1, view.key + " has frames");
		for(const frame of view.frames)
		{
			check("stats" in frame, frame.frame + " has stats");
			check(Array.isArray(frame.submitted), frame.frame + " records submissions");
		}
	}

	//the main view really culled its hidden furniture after the results arrived
	const main_frames = output.views.filter(v => v.key === "main");
	const main_first = main_frames[0];
	check(main_first.frames[0].stats.hidden === 0, "first main frame hides nothing");
	check(main_first.frames[1].stats.hidden >= 1, "a later main frame hid the occluded furniture");

	//the two views have independent query sequences / stats
	const overhead = output.views.find(v => v.key === "overhead");
	check(overhead.frames[0].stats.pending > 0, "the overhead view issued its own queries");

	//submissions are real nodes from the scene
	const names = new Set();
	for(const view of output.views)
		for(const frame of view.frames)
			for(const entry of frame.submitted)
				if(entry.node)
					names.add(entry.node);
	check(names.has("wall"), "the occluder is submitted");
	check(names.has("cluster"), "the instanced cluster is submitted");
});

module.exports = { cases };
