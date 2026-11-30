//Shared harness for the occlusion tests and the headless example.
//
//It loads the real production sources (gl-matrix, LiteGL, Rendeer and the
//occlusion culler) inside a vm context, and builds a Renderer with a recording
//WebGL2 device. The device only simulates query latency and records the GPU
//calls: collection, grouping, scheduling and compaction all come from the real
//production code.
"use strict";

const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const ROOT = path.resolve(__dirname, "..");

function createContext(withOcclusion)
{
	const ctx = vm.createContext({
		console,
		Float32Array,
		Float64Array,
		Int8Array,
		Int16Array,
		Int32Array,
		Uint8Array,
		Uint16Array,
		Uint32Array,
		Uint8ClampedArray,
		ArrayBuffer,
		DataView,
		Map,
		Set,
		WeakMap,
		WeakSet,
		WeakSet,
		setTimeout,
		clearTimeout,
		performance,
		HTMLCanvasElement: class HTMLCanvasElement {}
	});
	ctx.global = ctx;
	ctx.self = ctx;

	const files = ["external/gl-matrix.js", "external/litegl.js", "src/rendeer.js"];
	if(withOcclusion !== false)
		files.push("src/rendeer-occlusion.js");

	for(const file of files)
	{
		const full = path.join(ROOT, file);
		vm.runInContext(fs.readFileSync(full, "utf8"), ctx, { filename: file });
	}

	return ctx;
}

//A recording WebGL2 device. It is not a renderer; it only answers the calls
//litegl/Rendeer make while drawing and the queries the culler issues.
function createDevice(options)
{
	options = options || {};
	const gl = {};
	let next_object = 1;

	//gl enums used by the engine and by the culler
	const enums = {
		ARRAY_BUFFER: 34962,
		ELEMENT_ARRAY_BUFFER: 34963,
		STATIC_DRAW: 35044,
		DYNAMIC_DRAW: 35048,
		STREAM_DRAW: 35040,
		FLOAT: 5126,
		UNSIGNED_BYTE: 5121,
		UNSIGNED_SHORT: 5123,
		UNSIGNED_INT: 5125,
		BYTE: 5120,
		SHORT: 5122,
		INT: 5124,
		TRIANGLES: 4,
		TRIANGLE_STRIP: 5,
		TRIANGLE_FAN: 6,
		LINES: 1,
		POINTS: 0,
		DEPTH_TEST: 2929,
		CULL_FACE: 2884,
		BLEND: 3042,
		STENCIL_TEST: 2960,
		SCISSOR_TEST: 3089,
		COLOR_BUFFER_BIT: 16384,
		DEPTH_BUFFER_BIT: 256,
		STENCIL_BUFFER_BIT: 1024,
		COLOR_WRITEMASK: 2931,
		DEPTH_WRITEMASK: 2930,
		DEPTH_FUNC: 2932,
		LEQUAL: 515,
		ALWAYS: 519,
		GEQUAL: 518,
		CW: 2304,
		CCW: 2305,
		FRONT: 1028,
		BACK: 1029,
		FRONT_AND_BACK: 1032,
		LINEAR: 9729,
		NEAREST: 9728,
		LINEAR_MIPMAP_LINEAR: 9987,
		REPEAT: 10497,
		CLAMP_TO_EDGE: 33071,
		RGBA: 6408,
		RGB: 6407,
		LUMINANCE: 6409,
		DEPTH_COMPONENT: 6402,
		DEPTH_STENCIL: 34041,
		DEPTH_COMPONENT16: 33189,
		DEPTH_COMPONENT24: 33190,
		DEPTH_COMPONENT32F: 36012,
		UNSIGNED_INT_24_8_WEBGL: 34042,
		TEXTURE_2D: 3553,
		TEXTURE_CUBE_MAP: 34067,
		TEXTURE0: 33984,
		TEXTURE_MAG_FILTER: 10240,
		TEXTURE_MIN_FILTER: 10241,
		TEXTURE_WRAP_S: 10242,
		TEXTURE_WRAP_T: 10243,
		TEXTURE_CUBE_MAP_POSITIVE_X: 34069,
		FRAMEBUFFER: 36160,
		DRAW_FRAMEBUFFER: 36009,
		READ_FRAMEBUFFER: 36008,
		RENDERBUFFER: 36161,
		FRAMEBUFFER_BINDING: 36006,
		COLOR_ATTACHMENT0: 36064,
		DEPTH_ATTACHMENT: 36096,
		DEPTH_STENCIL_ATTACHMENT: 33306,
		FRAMEBUFFER_COMPLETE: 36053,
		RGBA4: 32854,
		DEPTH_COMPONENT16_BUFFER: 33189,
		VIEWPORT: 2978,
		MAX_TEXTURE_IMAGE_UNITS: 34930,
		MAX_TEXTURE_SIZE: 3379,
		MAX_VERTEX_ATTRIBS: 34921,
		MAX_CUBE_MAP_TEXTURE_SIZE: 34076,
		MAX_RENDERBUFFER_SIZE: 34024,
		MAX_VARYING_VECTORS: 36348,
		ACTIVE_UNIFORMS: 35718,
		ACTIVE_ATTRIBUTES: 35721,
		COMPILE_STATUS: 35713,
		LINK_STATUS: 35714,
		VERTEX_SHADER: 35633,
		FRAGMENT_SHADER: 35632,
		SAMPLER_2D: 35678,
		SAMPLER_CUBE: 35680,
		SAMPLER_3D: 35679,
		INT_SAMPLER_2D: 36298,
		INT_SAMPLER_CUBE: 36300,
		INT_SAMPLER_3D: 36299,
		UNSIGNED_INT_SAMPLER_2D: 36305,
		UNSIGNED_INT_SAMPLER_CUBE: 36307,
		UNSIGNED_INT_SAMPLER_3D: 36306,
		FLOAT_MAT2: 35674,
		FLOAT_MAT3: 35675,
		FLOAT_MAT4: 35676,
		FLOAT_VEC2: 35664,
		FLOAT_VEC3: 35665,
		FLOAT_VEC4: 35666,
		INT: 5124,
		BOOL: 35670,
		BOOL_VEC2: 35671,
		BOOL_VEC3: 35672,
		BOOL_VEC4: 35673,
		INT_VEC2: 35667,
		INT_VEC3: 35668,
		INT_VEC4: 35669,
		ANY_SAMPLES_PASSED: 35887,
		ANY_SAMPLES_PASSED_CONSERVATIVE: 36202,
		QUERY_RESULT: 34918,
		QUERY_RESULT_AVAILABLE: 34919,
		COLOR_CLEAR_VALUE: 3106,
		DEPTH_CLEAR_VALUE: 2931 + 5,
		STENCIL_CLEAR_VALUE: 2961,
		MAX_SAMPLES: 36183,
		RASTERIZER_DISCARD: 35977,
		CURRENT_PROGRAM: 35725,
		UNPACK_FLIP_Y_WEBGL: 37440,
		UNPACK_PREMULTIPLY_ALPHA_WEBGL: 37441
	};
	Object.assign(gl, enums);
	gl.webgl_version = 2;
	gl.context_id = 1;
	gl.canvas = { width: 64, height: 64, style: {} };
	gl.drawingBufferWidth = 64;
	gl.drawingBufferHeight = 64;

	//captured calls
	const calls = [];
	const query_log = [];
	function record(name, args)
	{
		calls.push({ name, args });
	}

	//state used by getParameter / isEnabled
	const state = {
		enabled: new Set([enums.DEPTH_TEST]),
		color_mask: [true, true, true, true],
		depth_mask: true,
		depth_func: enums.LEQUAL,
		viewport: new Float32Array([0, 0, 64, 64]),
		framebuffer: null,
		clear_color: new Float32Array([0, 0, 0, 0]),
		depth_clear: 1
	};
	gl.viewport_data = state.viewport;

	gl.viewport = function(a, b, c, d)
	{
		state.viewport[0] = a | 0;
		state.viewport[1] = b | 0;
		state.viewport[2] = c | 0;
		state.viewport[3] = d | 0;
		record("viewport", [a | 0, b | 0, c | 0, d | 0]);
	};
	gl._viewport_func = gl.viewport;
	gl.getViewport = function(out)
	{
		if(out)
		{
			out.set(state.viewport);
			return out;
		}
		return new Float32Array(state.viewport);
	};
	gl.setViewport = function(v)
	{
		gl.viewport(v[0], v[1], v[2], v[3]);
	};

	gl.enable = function(cap) { state.enabled.add(cap); record("enable", [cap]); };
	gl.disable = function(cap) { state.enabled.delete(cap); record("disable", [cap]); };
	gl.isEnabled = function(cap) { return state.enabled.has(cap); };
	gl.depthFunc = function(f) { state.depth_func = f; record("depthFunc", [f]); };
	gl.depthMask = function(m) { state.depth_mask = !!m; record("depthMask", [!!m]); };
	gl.colorMask = function(r, g, b, a) { state.color_mask = [!!r, !!g, !!b, !!a]; record("colorMask", [!!r, !!g, !!b, !!a]); };
	gl.clearColor = function(r, g, b, a) { state.clear_color.set([r, g, b, a]); record("clearColor", [r, g, b, a]); };
	gl.clearDepth = function(d) { state.depth_clear = d; record("clearDepth", [d]); };
	gl.clear = function(mask) { record("clear", [mask]); };
	gl.frontFace = function(mode) { record("frontFace", [mode]); };
	gl.cullFace = function(mode) { record("cullFace", [mode]); };
	gl.blendFunc = function(a, b) { record("blendFunc", [a, b]); };
	gl.stencilFunc = function() { record("stencilFunc", Array.from(arguments)); };
	gl.stencilOp = function() { record("stencilOp", Array.from(arguments)); };
	gl.stencilMask = function() { record("stencilMask", Array.from(arguments)); };
	gl.polygonOffset = function() { record("polygonOffset", Array.from(arguments)); };

	gl.bindFramebuffer = function(target, fb) { state.framebuffer = fb; record("bindFramebuffer", [target, fb]); };
	gl.getParameter = function(name)
	{
		switch(name)
		{
			case enums.FRAMEBUFFER_BINDING: return state.framebuffer;
			case enums.VIEWPORT: return new Float32Array(state.viewport);
			case enums.COLOR_WRITEMASK: return state.color_mask.slice();
			case enums.DEPTH_WRITEMASK: return state.depth_mask;
			case enums.DEPTH_FUNC: return state.depth_func;
			case enums.COLOR_CLEAR_VALUE: return new Float32Array(state.clear_color);
			case enums.MAX_TEXTURE_IMAGE_UNITS: return 16;
			case enums.MAX_TEXTURE_SIZE: return 4096;
			case enums.MAX_VERTEX_ATTRIBS: return 16;
			case enums.MAX_CUBE_MAP_TEXTURE_SIZE: return 4096;
			case enums.MAX_RENDERBUFFER_SIZE: return 4096;
			case enums.MAX_VARYING_VECTORS: return 8;
			case enums.MAX_SAMPLES: return 4;
			default: return 0;
		}
	};

	//framebuffers / renderbuffers / textures
	gl.createFramebuffer = function() { return { id: next_object++, kind: "fbo" }; };
	gl.createRenderbuffer = function() { return { id: next_object++, kind: "rbo" }; };
	gl.bindRenderbuffer = function() { record("bindRenderbuffer", Array.from(arguments)); };
	gl.renderbufferStorage = function() { record("renderbufferStorage", Array.from(arguments)); };
	gl.framebufferRenderbuffer = function() { record("framebufferRenderbuffer", Array.from(arguments)); };
	gl.framebufferTexture2D = function() { record("framebufferTexture2D", Array.from(arguments)); };
	gl.checkFramebufferStatus = function() { return enums.FRAMEBUFFER_COMPLETE; };
	gl.deleteFramebuffer = function() {};
	gl.deleteRenderbuffer = function() {};

	gl.createTexture = function() { return { id: next_object++, kind: "texture" }; };
	gl.bindTexture = function() { record("bindTexture", Array.from(arguments)); };
	gl.texImage2D = function() { record("texImage2D", Array.from(arguments)); };
	gl.texParameteri = function() { record("texParameteri", Array.from(arguments)); };
	gl.texParameterf = function() { record("texParameterf", Array.from(arguments)); };
	gl.generateMipmap = function() { record("generateMipmap", Array.from(arguments)); };
	gl.activeTexture = function() { record("activeTexture", Array.from(arguments)); };
	gl.deleteTexture = function() {};
	gl.pixelStorei = function() { record("pixelStorei", Array.from(arguments)); };

	//buffers
	gl.createBuffer = function() { return { id: next_object++, kind: "buffer" }; };
	gl.bindBuffer = function(target, buffer) { record("bindBuffer", [target, buffer]); };
	gl.bufferData = function(target, data) { record("bufferData", [target, data && data.length]); };
	gl.bufferSubData = function() { record("bufferSubData", Array.from(arguments)); };
	gl.deleteBuffer = function() {};

	//shaders and programs
	gl.createShader = function(type) { return { id: next_object++, kind: "shader", type }; };
	gl.shaderSource = function(shader, source) { record("shaderSource", [shader, source]); };
	gl.compileShader = function() { record("compileShader", Array.from(arguments)); };
	gl.getShaderParameter = function() { return true; };
	gl.getShaderInfoLog = function() { return ""; };
	gl.createProgram = function() { return { id: next_object++, kind: "program" }; };
	gl.attachShader = function() { record("attachShader", Array.from(arguments)); };
	gl.linkProgram = function() { record("linkProgram", Array.from(arguments)); };
	gl.getProgramParameter = function(program, param)
	{
		if(param === enums.ACTIVE_UNIFORMS)
			return 0;
		if(param === enums.ACTIVE_ATTRIBUTES)
			return 4;
		return true;
	};
	gl.getProgramInfoLog = function() { return ""; };
	gl.getActiveUniform = function() { return null; };
	const attribute_names = ["a_vertex", "a_normal", "a_coord", "u_model"];
	gl.getActiveAttrib = function(program, index)
	{
		const name = attribute_names[index];
		if(!name)
			return null;
		//u_model is a mat4 when instancing is enabled, a vec3 otherwise
		return { name, type: name === "u_model" ? enums.FLOAT_MAT4 : enums.FLOAT_VEC3, size: 1 };
	};
	gl.getUniformLocation = function() { return { loc: next_object++ }; };
	gl.getAttribLocation = function(program, name)
	{
		const index = attribute_names.indexOf(name);
		return index === -1 ? -1 : index;
	};
	gl.useProgram = function(program) { record("useProgram", [program]); };
	gl.deleteProgram = function() {};
	gl.deleteShader = function() {};

	//uniforms
	for(const fn of ["uniform1f", "uniform1i", "uniform1fv", "uniform1iv", "uniform2f", "uniform2fv",
		"uniform2i", "uniform2iv", "uniform3f", "uniform3fv", "uniform3i", "uniform3iv",
		"uniform4f", "uniform4fv", "uniform4i", "uniform4iv", "uniformMatrix2fv",
		"uniformMatrix3fv", "uniformMatrix4fv"])
		gl[fn] = function() {};

	//vertex attributes
	gl.enableVertexAttribArray = function() { record("enableVertexAttribArray", Array.from(arguments)); };
	gl.disableVertexAttribArray = function() { record("disableVertexAttribArray", Array.from(arguments)); };
	gl.vertexAttribPointer = function() { record("vertexAttribPointer", Array.from(arguments)); };
	gl.vertexAttribDivisor = function() { record("vertexAttribDivisor", Array.from(arguments)); };

	//draws
	gl.drawArrays = function(mode, first, count) { record("drawArrays", [mode, first, count]); };
	gl.drawElements = function(mode, count, type, offset) { record("drawElements", [mode, count, type, offset]); };
	gl.drawArraysInstanced = function() { record("drawArraysInstanced", Array.from(arguments)); };
	gl.drawElementsInstanced = function() { record("drawElementsInstanced", Array.from(arguments)); };

	//queries. A query is a plain object: `latency` is the number of polls after
	//which QUERY_RESULT_AVAILABLE becomes true (1 by default), `outcome` is the
	//verdict reported when it resolves (true == something was visible), and
	//`available` can be forced by the test. Deletions are logged so tests can
	//check the exact-once invariant.
	let current_query = null;
	gl.createQuery = function()
	{
		const query = {
			id: next_object++,
			kind: "query",
			polls: 0,
			available: false,
			latency: options.query_latency == null ? 1 : options.query_latency,
			outcome: options.query_outcome == null ? true : !!options.query_outcome,
			result: 0,
			active: false,
			finished: false,
			deleted: false,
			deleted_twice: false
		};
		query_log.push(query);
		return query;
	};
	gl.deleteQuery = function(query)
	{
		if(!query)
			return;
		if(query.deleted)
			query.deleted_twice = true;
		query.deleted = true;
		record("deleteQuery", [query.id]);
	};
	gl.beginQuery = function(target, query)
	{
		if(query && query.active)
			query.began_twice = true;
		if(query)
		{
			query.active = true;
			query.target = target;
			query.framebuffer = state.framebuffer;
			query.viewport = Array.from(state.viewport);
		}
		current_query = query;
		record("beginQuery", [target, query && query.id]);
	};
	gl.endQuery = function(target)
	{
		const query = current_query;
		current_query = null;
		record("endQuery", [target]);
		if(query)
		{
			query.active = false;
			query.finished = true;
			query.result = query.outcome ? 1 : 0;
		}
	};
	gl.getQueryParameter = function(query, param)
	{
		if(!query)
			return 0;
		if(param === enums.QUERY_RESULT_AVAILABLE)
		{
			if(query.polls === 0 && query.latency > 0)
				query.polls = 1;
			else
				query.polls++;
			if(!query.available && query.polls >= query.latency + 1)
				query.available = true;
			return query.available;
		}
		if(param === enums.QUERY_RESULT)
		{
			if(!query.available)
				throw new Error("QUERY_RESULT read before QUERY_RESULT_AVAILABLE");
			return query.result;
		}
		return 0;
	};

	//test controls
	gl.__calls = calls;
	gl.__state = state;
	gl.__queries = query_log;
	gl.__setQueryResult = function(query, result) { query.result = result ? 1 : 0; };
	gl.__reset = function() { calls.length = 0; query_log.length = 0; };
	gl.__countCalls = function(name) { return calls.filter(c => c.name === name).length; };
	gl.__callsNamed = function(name) { return calls.filter(c => c.name === name); };

	//extensions / feature lookups used while building the renderer
	gl.extensions = {
		ANGLE_instanced_arrays: null,
		EXT_texture_filter_anisotropic: null,
		OES_texture_float: null,
		OES_texture_half_float: null,
		WEBGL_depth_texture: null
	};
	gl.shaders = {};
	gl.textures = {};
	gl.meshes = {};
	gl.draw_calls = 0;

	return gl;
}

//Builds a world on top of a fresh context + device:
//  { ctx, gl, renderer, scene, camera, makeNode, addNode, culler }
function createWorld(options)
{
	options = options || {};
	const ctx = options.ctx || createContext(true);
	const gl = options.gl || createDevice(options.device || {});
	ctx.gl = gl;
	const renderer = new ctx.RD.Renderer(gl, { autoload_assets: false });

	//Arrays created in the Node realm are not `=== Array` inside the vm, and
	//litegl checks exactly that to detect lists of instance matrices. Build
	//them with the vm realm's Array so the harness mirrors user code that runs
	//in the same realm as the engine.
	const RealmArray = vm.runInContext("Array", ctx);
	function wrapArray(items)
	{
		const array = new RealmArray();
		for(let i = 0; i < items.length; ++i)
			array.push(items[i]);
		return array;
	}

	const scene = new ctx.RD.Scene();
	const camera = new ctx.RD.Camera();
	const camera_position = options.camera_position || [0, 0, 5];
	camera.lookAt(camera_position, options.camera_target || [0, 0, 0], [0, 1, 0]);
	camera.perspective(options.fov || 45, options.aspect || 1, options.near || 0.1, options.far || 100);
	camera.updateMatrices();
	camera.extractPlanes();

	const box_mesh = ctx.GL.Mesh.box({ sizex: 1, sizey: 1, sizez: 1 });

	let material_id = 0;
	function makeMaterial(name)
	{
		const material = new ctx.RD.Material();
		material.register(name || ("mat_" + (material_id++)));
		return material;
	}

	//A real SceneNode with a real mesh and material. `occluder` sets the flag,
	//`instances` attaches world-space instance matrices.
	function makeNode(opts)
	{
		opts = opts || {};
		const node = new ctx.RD.SceneNode();
		node._mesh = opts.mesh || box_mesh;
		node.material = (opts.material || makeMaterial()).name;
		node.name = opts.name || "";
		if(opts.position)
			node.position = opts.position;
		if(opts.scaling)
			node.scaling = opts.scaling;
		if(opts.occluder)
			node.flags.occluder = true;
		if(opts.opaque === false)
			node.getMaterial().blend_mode = ctx.RD.BLEND_ALPHA;
		if(opts.instances)
			node._instances = Array.isArray(opts.instances) ? wrapArray(opts.instances) : opts.instances;
		node.updateGlobalMatrix(true);
		return node;
	}

	function addNode(opts)
	{
		const node = makeNode(opts);
		scene.root.addChild(node);
		node.updateGlobalMatrix(true);
		return node;
	}

	const culler = options.culler === false ? null : new ctx.RD.OcclusionCuller(renderer, options.culler_options || {});
	if(culler)
		renderer.occlusion_culler = culler;

	return { ctx, gl, renderer, scene, camera, box_mesh, makeMaterial, makeNode, addNode, culler, wrapArray };
}

//Convenience: run one render and return the names/ids of the drawn nodes.
function renderedNodes(scene)
{
	const result = [];
	for(const node of scene._nodes)
		if(node.flags.was_rendered)
		{
			result.push(node);
			node.flags.was_rendered = false;
		}
	return result;
}

module.exports = { createContext, createDevice, createWorld, renderedNodes, ROOT };
