//Headless occlusion-culling example.
//
//Usage:
//  node examples/headless-occlusion.cjs <output.json>
//  (TASK_DEMO_OUTPUT is used when the argument is omitted)
//
//The example builds a small indoor scene out of the real SceneNode / Camera /
//Renderer classes and a recording WebGL2 device. It renders two views over
//several frames and writes, for each view, the sequence of submissions (where
//every candidate was drawn or culled) and the occlusion queries that were
//issued. No window or real GPU is needed: the device produces the query verdict
//from the world-space proxy the culler draws.
"use strict";

const fs = require("node:fs");
const path = require("node:path");
const { createWorld } = require("../tests/support.cjs");

function outputPath()
{
	return process.argv[2] || process.env.TASK_DEMO_OUTPUT || path.join(process.cwd(), "occlusion-demo.json");
}

function main()
{
	const out_path = outputPath();

	const w = createWorld({
		device: { query_latency: 0, query_outcome: true },
		camera_position: [0, 2.4, 8],
		camera_target: [0, 1.2, 0]
	});
	const ctx = w.ctx;
	const RD = ctx.RD;
	const mat4 = ctx.mat4;
	const culler = w.culler;
	const renderer = w.renderer;

	renderer.allow_instancing = true;
	renderer.supports_instancing = true;

	const wall_material = w.makeMaterial("wall");
	const box_material = w.makeMaterial("box");

	//A back wall flagged as an occluder. Everything behind it is occluded.
	const wall = w.addNode({ name: "wall", mesh: w.box_mesh, material: wall_material, position: [0, 2, -4.5], scaling: [16, 8, 0.4], occluder: true });

	//Furniture in front of the wall (visible) and behind it (occluded).
	const furniture = [];
	for(let i = 0; i < 3; ++i)
		furniture.push(w.addNode({ name: "front" + i, mesh: w.box_mesh, material: box_material, position: [(i - 1) * 1.6, 0.5, 2.6], scaling: [0.8, 1, 0.8] }));
	for(let i = 0; i < 3; ++i)
		furniture.push(w.addNode({ name: "behind" + i, mesh: w.box_mesh, material: box_material, position: [(i - 1) * 1.6, 0.5, -6], scaling: [0.8, 1, 0.8] }));

	//An instanced cluster in front of the wall.
	const cluster_models = [];
	for(let i = 0; i < 3; ++i)
	{
		const m = mat4.create();
		mat4.fromTranslation(m, [2.8, 0.5, 1.5 - i * 1.1]);
		cluster_models.push(m);
	}
	const cluster = w.addNode({ name: "cluster", mesh: w.box_mesh, material: box_material, instances: cluster_models });

	//Give every issued query a verdict from the proxy's world position: proxies
	//whose centre is behind the wall (z below the wall plane) report occluded.
	const WALL_Z = -4.5;
	let last_proxy_bbox = null;
	const drawProxy = culler._drawProxy;
	culler._drawProxy = function(shader, mesh, camera, bbox)
	{
		last_proxy_bbox = bbox;
		return drawProxy.call(this, shader, mesh, camera, bbox);
	};
	const createQuery = w.gl.createQuery;
	w.gl.createQuery = function()
	{
		const query = createQuery.apply(w.gl, arguments);
		//the culler draws the proxy right after creating the query, so read the
		//centre from the bounds it just recorded
		const bbox = last_proxy_bbox;
		query.outcome = !bbox || bbox[2] > WALL_Z;
		query.latency = 0;
		return query;
	};

	const views = [];

	function renderView(key, camera, frames)
	{
		const record = { key, frames: [] };
		culler.setView(key, 1);

		for(let frame = 0; frame < frames; ++frame)
		{
			for(const node of w.scene._nodes)
				node.flags.was_rendered = false;

			w.gl.__reset();

			//observe what the renderer actually submits to the forward pass
			const submitted = [];
			const original_forward = renderer.renderForward;
			renderer.renderForward = function(cam, renderables, lights)
			{
				for(const rc of renderables)
				{
					if(rc.instances && rc.instances.length)
						submitted.push({ node: rc.node.name || "?", kind: "instanced", instances: rc.instances.length });
					else
						submitted.push({ node: rc.node.name || "?", kind: "mesh", instances: 1 });
				}
				return original_forward.call(renderer, cam, renderables, lights);
			};

			let stats;
			try
			{
				renderer.render(w.scene, camera);
				stats = culler.getStats(key);
			}
			finally
			{
				renderer.renderForward = original_forward;
			}

			const pending = w.gl.__queries.filter(q => !q.deleted).length;
			const definition_brackets = w.gl.__calls
				.filter(c => c.name === "beginQuery" || c.name === "endQuery")
				.map(c => c.name === "beginQuery" ? "begin:" + c.args[1] : "end");
			const issued = definition_brackets.filter(name => name.startsWith("begin")).length;

			record.frames.push({
				frame,
				submitted,
				stats,
				query_sequence: definition_brackets,
				issued_queries: issued,
				pending_queries: pending
			});
		}

		views.push(record);
	}

	renderView("main", w.camera, 4);

	//A second view: an overhead camera with a different frustum. Its query
	//results must stay separate from the main view.
	const overhead = new RD.Camera();
	overhead.lookAt([0, 10, 0.01], [0, 0, 0], [0, 1, 0]);
	overhead.perspective(60, 1, 0.5, 60);
	overhead.updateMatrices();
	overhead.extractPlanes();
	renderView("overhead", overhead, 3);

	//A/B/A: return to the main view; its own results must still be there.
	culler.setView("main", 1);
	for(const node of w.scene._nodes)
		node.flags.was_rendered = false;
	w.gl.__reset();
	renderer.render(w.scene, w.camera);
	views.push({
		key: "main",
		frames: [{
			frame: "after-overhead",
			submitted: w.scene._nodes.filter(n => n.flags.was_rendered).map(n => ({ node: n.name || "?" })),
			stats: culler.getStats("main"),
			query_sequence: w.gl.__calls.filter(c => c.name === "beginQuery" || c.name === "endQuery").map(c => c.name),
			issued_queries: w.gl.__calls.filter(c => c.name === "beginQuery").length,
			pending_queries: culler.getStats("main").pending
		}]
	});

	const output = {
		generated_by: "examples/headless-occlusion.cjs",
		max_queries: culler.maxQueries,
		views
	};

	fs.mkdirSync(path.dirname(path.resolve(out_path)), { recursive: true });
	fs.writeFileSync(out_path, JSON.stringify(output, null, 2));
	console.log("wrote " + out_path);
	return output;
}

if(require.main === module)
	main();

module.exports = { main };
