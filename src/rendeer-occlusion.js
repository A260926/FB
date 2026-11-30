//Optional WebGL2 occlusion culling for Rendeer.js
//
//Usage:
//  var culler = new RD.OcclusionCuller( renderer, { maxQueries: 64 } );
//  renderer.occlusion_culler = culler;
//
//  //once per view (a camera / render target pair), and every time the set of
//  //occluders changes, bump the revision:
//  culler.setView( "main", revision );
//  renderer.render( scene, camera );
//  var stats = culler.getStats( "main" ); //{ pending, issued, hidden }
//
//Lifetime:
//  A view keeps the queries issued for it until they resolve. releaseView(key)
//  frees everything belonging to that view and can be called many times. When
//  you are done with the culler call dispose(); it frees every outstanding
//  query and the helper resources. Both releaseView() and dispose() leave the
//  object usable: a later setView()/render() starts from scratch.
//
//Behaviour:
//  * Only the native forward path of Renderer.render is supported. Rendering
//    with a custom pipeline while a culler is attached throws.
//  * WebGL1 contexts never use occlusion queries: every candidate stays
//    visible.
//  * The culler clears the depth of the actual render target, renders the
//    depth of nodes flagged with node.flags.occluder === true, issues
//    ANY_SAMPLES_PASSED_CONSERVATIVE queries for the remaining rigid opaque
//    candidates and finally lets the renderer draw the visible content.
//  * Results that are not ready, or that were produced for another camera,
//    viewport, revision or world bounding box, are ignored (visible).
//  * Instances are tested and compacted one by one, preserving the original
//    instance order and never touching the source arrays or matrices.

;(function(global)
{
"use strict";

var RD = global.RD;
if(!RD)
	return;

var DEFAULT_MAX_QUERIES = 64;
var EPSILON = 0.00001;

function isPositiveInteger(v)
{
	return typeof v === "number" && isFinite(v) && v > 0 && Math.floor(v) === v;
}

function numbersEqual(a, b)
{
	if(!a || !b || a.length !== b.length)
		return false;
	for(var i = 0; i < a.length; ++i)
		if(Math.abs(a[i] - b[i]) > EPSILON)
			return false;
	return true;
}

function bboxEqual(a, b)
{
	return numbersEqual(a, b);
}

//litegl packs per-instance uniforms by flattening an array of matrices as soon
//as `values.constructor === Array`. `kept` is a plain JavaScript array, but it
//may come from a different realm; build it with the same Array constructor the
//engine uses so the check holds. The matrices themselves are shared, never
//modified.
function flattenInstances(models)
{
	var flat = [];
	for(var i = 0; i < models.length; ++i)
		flat.push(models[i]);
	return flat;
}

//A BBox is [center(3), halfsize(3), min(3), max(3), radius].

/**
* OcclusionCuller constructor.
* @class OcclusionCuller
* @constructor
* @param {RD.Renderer} renderer the renderer that will be culled
* @param {Object} [options] { maxQueries: positive integer, defaults to 64 }
*/
function OcclusionCuller(renderer, options)
{
	if(!renderer || !renderer.gl)
		throw new Error("RD.OcclusionCuller: a renderer with a WebGL context is required");

	options = options || {};
	var max_queries = options.maxQueries;
	if(max_queries === undefined)
		max_queries = DEFAULT_MAX_QUERIES;
	else if(!isPositiveInteger(max_queries))
		throw new Error("RD.OcclusionCuller: maxQueries must be a positive integer");

	this.renderer = renderer;
	this.gl = renderer.gl;
	this.maxQueries = max_queries;

	this.views = new Map();
	this._current_key = null;
	this._currentFrame = 0;

	//node identities are stable even if the node is detached and re-attached,
	//and they do not touch the node (which may be a plain object)
	this._node_ids = new WeakMap();
	this._next_node_id = 1;

	this._depth_shader = null;
	this._depth_shader_checked = false;
	this._proxy_mesh = null;
	this._proxy_mesh_checked = false;

	this._temp_bbox = null;
	if(global.BBox)
		this._temp_bbox = global.BBox.create();
	this._proxy_matrix = global.mat4 ? global.mat4.create() : new Float32Array(16);
}

RD.OcclusionCuller = OcclusionCuller;

OcclusionCuller.prototype._nodeId = function(node)
{
	var id = this._node_ids.get(node);
	if(id === undefined)
	{
		id = this._next_node_id++;
		this._node_ids.set(node, id);
	}
	return id;
};

OcclusionCuller.prototype._viewKey = function()
{
	return this._current_key != null ? this._current_key : "";
};

OcclusionCuller.prototype._ensureView = function(key)
{
	var view = this.views.get(key);
	if(!view)
	{
		view = {
			key: key,
			revision: 0,
			records: new Map(),
			order: [],
			cursor: 0,
			issued: 0,
			hidden: 0,
			outstanding: 0,
			frame: 0
		};
		this.views.set(key, view);
	}
	return view;
};

//A new revision means every cached verdict and every in-flight query belongs
//to an older occluder set. Drop the verdicts; pending queries keep going (we
//never block) and are discarded when they resolve.
OcclusionCuller.prototype._invalidateView = function(view)
{
	view.records.forEach(function(record)
	{
		record.state = "visible";
		record.state_revision = null;
		record.state_camera_sig = null;
		record.state_viewport_sig = null;
		record.state_target = null;
		record.state_bbox = null;
	});
};

/**
* Selects the view that the next renders belong to.
* @method setView
* @param {String} key view name
* @param {Number} revision increment it whenever the occluders change
*/
OcclusionCuller.prototype.setView = function(key, revision)
{
	if(key == null)
		key = "";
	if(revision == null)
		revision = 0;

	var view = this._ensureView(key);
	if(this._current_key === key)
	{
		if(view.revision !== revision)
		{
			view.revision = revision;
			this._invalidateView(view);
		}
		return;
	}

	this._current_key = key;
	if(view.revision !== revision)
	{
		view.revision = revision;
		this._invalidateView(view);
	}
};

/**
* Returns the statistics of the last render of a view.
* @method getStats
* @param {String} key view name
* @return {Object} { pending, issued, hidden }
*/
OcclusionCuller.prototype.getStats = function(key)
{
	if(key == null)
		key = this._viewKey();
	var view = this.views.get(key);
	if(!view)
		return { pending: 0, issued: 0, hidden: 0 };

	var pending = 0;
	view.records.forEach(function(record)
	{
		if(record.pending)
			pending++;
	});

	return {
		pending: pending,
		issued: view.issued,
		hidden: view.hidden
	};
};

OcclusionCuller.prototype._deleteRecordQuery = function(record)
{
	if(!record.pending || !record.query)
	{
		record.pending = false;
		record.query = null;
		return;
	}

	var query = record.query;
	record.query = null;
	record.pending = false;

	try
	{
		this.gl.deleteQuery(query);
	}
	catch(e)
	{
		//the context may be lost; the query is no longer usable anyway
	}
};

OcclusionCuller.prototype._releaseView = function(view)
{
	var that = this;
	view.records.forEach(function(record)
	{
		if(record.pending)
		{
			that._deleteRecordQuery(record);
			view.outstanding = Math.max(0, view.outstanding - 1);
		}
	});
	view.records.clear();
	view.order.length = 0;
	view.outstanding = 0;
	view.issued = 0;
	view.hidden = 0;
};

/**
* Releases all queries and state of one view. Safe to call repeatedly.
* @method releaseView
* @param {String} key view name
*/
OcclusionCuller.prototype.releaseView = function(key)
{
	if(key == null)
		key = this._viewKey();
	var view = this.views.get(key);
	if(!view)
	{
		if(this._current_key === key)
			this._current_key = null;
		return;
	}

	this._releaseView(view);
	this.views.delete(key);

	if(this._current_key === key)
		this._current_key = null;
};

/**
* Releases every query and helper resource. Safe to call repeatedly, and the
* culler remains usable afterwards.
* @method dispose
*/
OcclusionCuller.prototype.dispose = function()
{
	var that = this;
	this.views.forEach(function(view)
	{
		that._releaseView(view);
	});
	this.views.clear();
	this._current_key = null;

	this._cleanupHelpers();
};

OcclusionCuller.prototype._cleanupHelpers = function()
{
	//only delete the shader when the culler created it; the renderer's flat
	//shader and the shared UberShader entries must survive a dispose()
	if(this._depth_shader && this._depth_shader_owned)
	{
		try
		{
			if(this._depth_shader.delete)
				this._depth_shader.delete();
		}
		catch(e) {}
	}
	this._depth_shader = null;
	this._depth_shader_checked = false;
	this._depth_shader_owned = false;
	this._proxy_mesh = null;
	this._proxy_mesh_checked = false;
};

//Called by Renderer.render for empty scenes so the per-render stats do not
//leak from the previous frame. Pending queries are simply left alone; they
//will be collected by the next real frame or by releaseView/dispose.
OcclusionCuller.prototype.notifyEmptyFrame = function()
{
	var view = this.views.get(this._viewKey());
	if(!view)
		return;
	view.issued = 0;
	view.hidden = 0;
	view.records.forEach(function(record)
	{
		record.state = "visible";
		record.state_revision = null;
		record.state_camera_sig = null;
		record.state_viewport_sig = null;
		record.state_target = null;
		record.state_bbox = null;
	});
};

//A WebGL1 frame never issues queries. Any query left from before the context
//became unusable stays pending and is freed by releaseView()/dispose(); its
//verdict can never hide anything because the cached state is cleared here.
OcclusionCuller.prototype._dropStaleQueries = function(view)
{
	view.records.forEach(function(record)
	{
		record.state = "visible";
		record.state_revision = null;
		record.state_camera_sig = null;
		record.state_viewport_sig = null;
		record.state_target = null;
		record.state_bbox = null;
	});
};

OcclusionCuller.prototype._supportsQueries = function()
{
	var gl = this.gl;
	if(!gl)
		return false;
	if(gl.webgl_version != null && gl.webgl_version < 2)
		return false;
	return typeof gl.createQuery === "function" &&
		typeof gl.beginQuery === "function" &&
		typeof gl.endQuery === "function" &&
		typeof gl.getQueryParameter === "function" &&
		gl.ANY_SAMPLES_PASSED_CONSERVATIVE != null &&
		gl.QUERY_RESULT_AVAILABLE != null;
};

OcclusionCuller.prototype._getDepthShader = function()
{
	if(this._depth_shader_checked)
		return this._depth_shader;
	this._depth_shader_checked = true;

	var renderer = this.renderer;
	//the flat shader generated by Renderer.createShaders is exactly what we
	//need: a_vertex + u_model + u_viewprojection
	if(renderer._flat_shader)
	{
		this._depth_shader = renderer._flat_shader;
		return this._depth_shader;
	}
	if(renderer.pipelineShader && renderer.pipelineShader.getShader)
	{
		try
		{
			this._depth_shader = renderer.pipelineShader.getShader(0);
		}
		catch(e)
		{
			this._depth_shader = null;
		}
		if(this._depth_shader)
			return this._depth_shader;
	}
	if(global.GL && global.GL.Shader)
	{
		try
		{
			this._depth_shader = new global.GL.Shader(
				`precision highp float;
				attribute vec3 a_vertex;
				uniform mat4 u_model;
				uniform mat4 u_viewprojection;
				void main() {
					gl_Position = u_viewprojection * u_model * vec4(a_vertex, 1.0);
				}`,
				`precision highp float;
				void main() {}`
			);
			this._depth_shader_owned = true;
		}
		catch(e)
		{
			this._depth_shader = null;
		}
	}
	return this._depth_shader;
};

OcclusionCuller.prototype._getProxyMesh = function()
{
	if(this._proxy_mesh_checked)
		return this._proxy_mesh;
	this._proxy_mesh_checked = true;

	if(global.GL && global.GL.Mesh && global.GL.Mesh.box)
	{
		try
		{
			this._proxy_mesh = global.GL.Mesh.box({ sizex: 2, sizey: 2, sizez: 2 });
		}
		catch(e)
		{
			this._proxy_mesh = null;
		}
	}
	return this._proxy_mesh;
};

/* --------------------------------------------------------------------------
*  GL state helpers
* ------------------------------------------------------------------------ */

OcclusionCuller.prototype._getViewport = function()
{
	var gl = this.gl;
	if(gl.viewport_data)
		return new Float32Array(gl.viewport_data);
	if(gl.getParameter && gl.VIEWPORT != null)
	{
		var v = gl.getParameter(gl.VIEWPORT);
		if(v)
			return new Float32Array(v);
	}
	return new Float32Array([0,0,0,0]);
};

OcclusionCuller.prototype._setViewport = function(viewport)
{
	var gl = this.gl;
	if(gl.setViewport)
		gl.setViewport(viewport);
	else if(gl.viewport)
		gl.viewport(viewport[0], viewport[1], viewport[2], viewport[3]);
};

OcclusionCuller.prototype._getParam = function(name, fallback)
{
	var gl = this.gl;
	if(name == null || !gl.getParameter)
		return fallback;
	try
	{
		var value = gl.getParameter(name);
		if(value == null)
			return fallback;
		if(value.constructor === Float32Array || value.constructor === Array)
			return Array.prototype.slice.call(value);
		return value;
	}
	catch(e)
	{
		return fallback;
	}
};

OcclusionCuller.prototype._isEnabled = function(name, fallback)
{
	var gl = this.gl;
	if(name == null)
		return fallback;
	try
	{
		if(typeof gl.isEnabled === "function")
			return gl.isEnabled(name);
	}
	catch(e) {}
	return fallback;
};

OcclusionCuller.prototype._saveState = function()
{
	var gl = this.gl;
	return {
		viewport: this._getViewport(),
		color_mask: this._getParam(gl.COLOR_WRITEMASK, [true,true,true,true]),
		depth_mask: this._getParam(gl.DEPTH_WRITEMASK, true),
		depth_func: this._getParam(gl.DEPTH_FUNC, gl.LEQUAL),
		depth_test: this._isEnabled(gl.DEPTH_TEST, true),
		cull_face: this._isEnabled(gl.CULL_FACE, false),
		stencil: this._isEnabled(gl.STENCIL_TEST, false),
		blend: this._isEnabled(gl.BLEND, false)
	};
};

OcclusionCuller.prototype._restoreState = function(saved)
{
	if(!saved)
		return;
	var gl = this.gl;
	try
	{
		gl.depthFunc(saved.depth_func);
		gl.depthMask(saved.depth_mask);
		if(saved.color_mask)
			gl.colorMask(!!saved.color_mask[0], !!saved.color_mask[1], !!saved.color_mask[2], !!saved.color_mask[3]);
		this._toggle(gl.DEPTH_TEST, saved.depth_test);
		this._toggle(gl.CULL_FACE, saved.cull_face);
		this._toggle(gl.STENCIL_TEST, saved.stencil);
		this._toggle(gl.BLEND, saved.blend);
		this._setViewport(saved.viewport);
	}
	catch(e) {}
};

OcclusionCuller.prototype._toggle = function(cap, enabled)
{
	var gl = this.gl;
	if(cap == null)
		return;
	if(enabled)
		gl.enable(cap);
	else
		gl.disable(cap);
};

//State to draw depth/proxies: no color, no stencil, no culling, no blending.
OcclusionCuller.prototype._setQueryState = function(depth_write)
{
	var gl = this.gl;
	if(gl.colorMask)
		gl.colorMask(false, false, false, false);
	if(gl.depthMask)
		gl.depthMask(!!depth_write);
	this._toggle(gl.DEPTH_TEST, true);
	if(gl.depthFunc)
		gl.depthFunc(gl.LEQUAL);
	this._toggle(gl.CULL_FACE, false);
	this._toggle(gl.STENCIL_TEST, false);
	this._toggle(gl.BLEND, false);
};

//State for the normal draw: keep the caller's masks but use LEQUAL so that an
//occluder drawn by the prepass does not reject its own normal fragments.
OcclusionCuller.prototype._setMainState = function(saved)
{
	var gl = this.gl;
	if(saved.color_mask)
		gl.colorMask(!!saved.color_mask[0], !!saved.color_mask[1], !!saved.color_mask[2], !!saved.color_mask[3]);
	gl.depthMask(saved.depth_mask);
	this._toggle(gl.DEPTH_TEST, saved.depth_test);
	if(saved.depth_test)
		gl.depthFunc(gl.LEQUAL);
	this._toggle(gl.CULL_FACE, saved.cull_face);
	this._toggle(gl.STENCIL_TEST, saved.stencil);
	this._toggle(gl.BLEND, saved.blend);
};

/* --------------------------------------------------------------------------
*  Eligibility
* ------------------------------------------------------------------------ */

OcclusionCuller.prototype._isOpaqueTriangle = function(rc)
{
	var gl = this.gl;
	var material = rc.material;
	if(!material || material.render)
		return false;
	if(material.blend_mode !== RD.BLEND_NONE)
		return false;
	if(material.alphaMode === "BLEND" || material.alphaMode === "MASK")
		return false;

	var primitive = rc.primitive;
	if(primitive == null || primitive === -1)
		primitive = gl.TRIANGLES;
	return primitive === gl.TRIANGLES || primitive === gl.TRIANGLE_STRIP || primitive === gl.TRIANGLE_FAN;
};

OcclusionCuller.prototype._isRigid = function(rc)
{
	return !rc.skin && !rc.morphs;
};

OcclusionCuller.prototype._isCandidateEligible = function(rc)
{
	if(!rc.node || !rc.mesh)
		return false;
	if(!this._isOpaqueTriangle(rc))
		return false;
	if(!this._isRigid(rc))
		return false;
	return true;
};

OcclusionCuller.prototype._isOccluderEligible = function(rc)
{
	if(!this._isCandidateEligible(rc))
		return false;
	if(rc.instances && rc.instances.length)
		return false;
	return true;
};

/* --------------------------------------------------------------------------
*  Bounds
* ------------------------------------------------------------------------ */

OcclusionCuller.prototype._worldBBox = function(rc, instance_index)
{
	var bb = this._temp_bbox;
	if(!bb)
		return null;

	if(instance_index >= 0)
	{
		var mesh_bb = rc.mesh && rc.mesh.getBoundingBox ? rc.mesh.getBoundingBox() : null;
		if(!mesh_bb)
			return null;
		var model = rc.instances[instance_index];
		global.BBox.transformMat4(bb, mesh_bb, model);
		return bb;
	}

	if(rc.bounding)
	{
		bb.set(rc.bounding);
		return bb;
	}
	return null;
};

OcclusionCuller.prototype._cameraInside = function(camera, bb)
{
	var p = camera._position || camera.position;
	if(!p)
		return false;
	return p[0] >= bb[6] && p[0] <= bb[9] &&
		p[1] >= bb[7] && p[1] <= bb[10] &&
		p[2] >= bb[8] && p[2] <= bb[11];
};

OcclusionCuller.prototype._crossesNearPlane = function(camera, bb)
{
	var planes = camera._frustrum_planes;
	if(!planes)
	{
		if(camera.extractPlanes)
			camera.extractPlanes();
		planes = camera._frustrum_planes;
	}
	if(!planes || !planes[5])
		return false;

	var near = planes[5];
	var min_distance = Infinity;
	var max_distance = -Infinity;
	var cx = bb[0], cy = bb[1], cz = bb[2];
	var hx = bb[3], hy = bb[4], hz = bb[5];

	for(var i = 0; i < 8; ++i)
	{
		var x = cx + ((i & 1) ? hx : -hx);
		var y = cy + ((i & 2) ? hy : -hy);
		var z = cz + ((i & 4) ? hz : -hz);
		var d = near[0] * x + near[1] * y + near[2] * z + near[3];
		if(d < min_distance) min_distance = d;
		if(d > max_distance) max_distance = d;
	}

	return min_distance < 0 && max_distance > 0;
};

/* --------------------------------------------------------------------------
*  Drawing
* ------------------------------------------------------------------------ */

OcclusionCuller.prototype._drawOccluder = function(shader, rc, camera)
{
	var gl = this.gl;
	var mesh = rc.mesh;
	if(!mesh || !mesh.vertexBuffers || !mesh.vertexBuffers.vertices)
		return;

	var primitive = rc.primitive;
	if(primitive !== gl.TRIANGLES && primitive !== gl.TRIANGLE_STRIP && primitive !== gl.TRIANGLE_FAN)
		primitive = gl.TRIANGLES;

	shader.uniforms({ u_model: rc.model, u_viewprojection: camera._viewprojection_matrix });

	var index_name = rc.index_buffer_name || "triangles";
	var group = null;
	if(rc.group_index != null && rc.group_index !== -1 && mesh.info && mesh.info.groups)
		group = mesh.info.groups[rc.group_index];

	var draw = shader.drawRange || shader.draw;
	if(group && shader.drawRange)
		shader.drawRange(mesh, primitive, group.start, group.length, index_name);
	else if(rc.draw_range && shader.drawRange)
		shader.drawRange(mesh, primitive, rc.draw_range[0], rc.draw_range[1], index_name);
	else if(shader.draw)
		shader.draw(mesh, primitive, index_name);
};

OcclusionCuller.prototype._drawProxy = function(shader, mesh, camera, bb)
{
	var gl = this.gl;
	var matrix = this._proxy_matrix;
	matrix[0] = bb[3]; matrix[1] = 0; matrix[2] = 0; matrix[3] = 0;
	matrix[4] = 0; matrix[5] = bb[4]; matrix[6] = 0; matrix[7] = 0;
	matrix[8] = 0; matrix[9] = 0; matrix[10] = bb[5]; matrix[11] = 0;
	matrix[12] = bb[0]; matrix[13] = bb[1]; matrix[14] = bb[2]; matrix[15] = 1;

	shader.uniforms({ u_model: matrix, u_viewprojection: camera._viewprojection_matrix });
	shader.draw(mesh, gl.TRIANGLES, "triangles");
};

/* --------------------------------------------------------------------------
*  Query bookkeeping
* ------------------------------------------------------------------------ */

OcclusionCuller.prototype._drainResults = function(view, frame)
{
	var gl = this.gl;
	var that = this;

	view.records.forEach(function(record)
	{
		if(!record.pending || !record.query)
			return;

		var available = false;
		try
		{
			available = !!gl.getQueryParameter(record.query, gl.QUERY_RESULT_AVAILABLE);
		}
		catch(e)
		{
			available = false;
		}

		if(!available)
			return;

		var result = 0;
		try
		{
			result = gl.getQueryParameter(record.query, gl.QUERY_RESULT);
		}
		catch(e)
		{
			result = 0;
		}

		//the query is done: exactly one delete for the query object
		that._deleteRecordQuery(record);
		view.outstanding = Math.max(0, view.outstanding - 1);

		//a result produced for another revision, camera, viewport, target or
		//world bounding box is discarded; it must not hide the new state
		var stale = record.issued_revision !== view.revision ||
			!record.issued_camera_sig ||
			!numbersEqual(record.issued_camera_sig, frame.camera_sig) ||
			!record.issued_viewport_sig ||
			!numbersEqual(record.issued_viewport_sig, frame.viewport_sig) ||
			record.issued_target !== frame.target_sig ||
			!record.current_bbox ||
			!record.issued_bbox ||
			!bboxEqual(record.issued_bbox, record.current_bbox) ||
			record.skip_query;

		if(stale)
			return;

		if(result > 0)
			record.state = "visible";
		else
			record.state = "hidden";
		record.state_revision = record.issued_revision;
		record.state_camera_sig = record.issued_camera_sig;
		record.state_viewport_sig = record.issued_viewport_sig;
		record.state_target = record.issued_target;
		record.state_bbox = record.issued_bbox;
	});
};

/* --------------------------------------------------------------------------
*  Render hooks
* ------------------------------------------------------------------------ */

OcclusionCuller.prototype._beginFrame = function(renderer, camera, renderables, target_fbo, scene)
{
	var view = this._ensureView(this._viewKey());
	view.frame++;
	view.issued = 0;
	view.hidden = 0;

	var frame = {
		view: view,
		camera: camera,
		saved: null,
		camera_sig: camera._viewprojection_matrix ? new Float32Array(camera._viewprojection_matrix) : new Float32Array(16),
		viewport_sig: this._getViewport(),
		//the render target is part of the signature: query results computed for
		//the screen must not decide a render into a texture (or vice versa)
		target_sig: target_fbo ? target_fbo : null
	};

	if(!this._supportsQueries())
	{
		//WebGL1: keep every candidate visible, never touch query state and let
		//the renderer follow its ordinary path (no depth prepass, no queries)
		this._dropStaleQueries(view);
		return null;
	}

	var gl = this.gl;
	global.gl = gl;

	frame.saved = this._frame_saved = this._saveState();

	try
	{
		//1. clear depth on the actual render target
		this._setQueryState(true);
		gl.depthMask(true);
		gl.clear(gl.DEPTH_BUFFER_BIT);

		//2. occluder depth prepass
		var shader = this._getDepthShader();
		var proxy_mesh = this._getProxyMesh();

		if(shader)
		{
			for(var i = 0; i < renderables.length; ++i)
			{
				var rc = renderables[i];
				var node = rc.node;
				if(!node || !node.flags || node.flags.occluder !== true)
					continue;
				if(!this._isOccluderEligible(rc))
					continue;
				this._drawOccluder(shader, rc, camera);
			}
		}

		//step 3: visit every candidate, refresh its bounds and pick up its
		//cached verdict; this also retires records that vanished
		var built = this._visitRenderables(view, frame, renderables, camera);

		//step 4: resolve the queries that became available before drawing, so
		//this frame already benefits from them
		this._drainResults(view, frame);

		//step 5: build the visible list and the schedule from the fresh states
		var visible = this._buildVisibleList(view, frame, built.entries);

		//step 6: issue the next round within the budget
		this._scheduleQueries(view, frame, built.entries, camera, shader, proxy_mesh);

		//step 7: normal drawing state, the prepass depth must not reject the
		//ordinary drawing of the very same occluders
		this._setMainState(frame.saved);

		return visible;
	}
	catch(e)
	{
		this._restoreState(frame.saved);
		this._frame_saved = null;
		throw e;
	}
};

OcclusionCuller.prototype._endFrame = function()
{
	if(this._frame_saved)
		this._restoreState(this._frame_saved);
	this._frame_saved = null;
};

//Visit every renderable and refresh the per-candidate state without deciding
//yet what is visible. Each entry is one of:
//  { rc, kind: "plain" }                       - always drawn
//  { rc, kind: "single", record, descriptor }  - one record for the bbox
//  { rc, kind: "instanced", instances: [...] }  - one record per instance
//The cached verdicts exist by the time this returns; _drainResults then
//applies any query that resolved, and _buildVisibleList decides visibility.
OcclusionCuller.prototype._visitRenderables = function(view, frame, renderables, camera)
{
	var entries = [];
	var frame_seen = new Set();

	for(var i = 0; i < renderables.length; ++i)
	{
		var rc = renderables[i];
		var node = rc.node;
		if(!node)
		{
			entries.push({ rc: rc, kind: "plain" });
			continue;
		}

		//occluders take part in the prepass but are never culled
		if(node.flags && node.flags.occluder === true)
		{
			entries.push({ rc: rc, kind: "plain" });
			continue;
		}

		if(!this._isCandidateEligible(rc))
		{
			//unsupported candidates always stay visible
			entries.push({ rc: rc, kind: "plain" });
			continue;
		}

		var slot = rc.group_index == null ? -1 : rc.group_index;

		if(rc.instances && rc.instances.length)
		{
			var instances = [];
			for(var j = 0; j < rc.instances.length; ++j)
			{
				var instance_bb = this._worldBBox(rc, j);
				if(!instance_bb)
				{
					instances.push({ model: rc.instances[j], index: j, record: null });
					continue;
				}
				var bb_copy = new Float32Array(instance_bb);
				var record = this._evaluateCandidate(view, frame, node, slot, j, bb_copy, camera);
				frame_seen.add(record.key);
				instances.push({ model: rc.instances[j], index: j, record: record, bbox: bb_copy });
			}
			entries.push({ rc: rc, kind: "instanced", instances: instances });
			continue;
		}

		var bb = this._worldBBox(rc, -1);
		if(!bb)
		{
			entries.push({ rc: rc, kind: "plain" });
			continue;
		}
		var single_bbox = new Float32Array(bb);
		var single_record = this._evaluateCandidate(view, frame, node, slot, -1, single_bbox, camera);
		frame_seen.add(single_record.key);
		entries.push({ rc: rc, kind: "single", record: single_record, bbox: single_bbox });
	}

	//Retire records that were not seen in this frame. A detached node, an
	//object that left the frustum or a candidate that stopped being eligible
	//must not consume an old result later, so its in-flight query is freed
	//(exactly once) and the record disappears. Re-attaching the node creates a
	//fresh record instead of reusing the old verdict.
	var that = this;
	view.records.forEach(function(record, key)
	{
		if(frame_seen.has(key))
			return;
		if(record.pending)
		{
			that._deleteRecordQuery(record);
			view.outstanding = Math.max(0, view.outstanding - 1);
		}
		view.records.delete(key);
	});

	//stable round-robin order: keep the previous order and append new keys
	var new_order = [];
	for(var k = 0; k < view.order.length; ++k)
	{
		var key = view.order[k];
		if(view.records.has(key))
			new_order.push(key);
	}
	frame_seen.forEach(function(key)
	{
		if(new_order.indexOf(key) === -1 && view.records.has(key))
			new_order.push(key);
	});
	view.order = new_order;
	if(view.order.length)
		view.cursor = view.cursor % view.order.length;
	else
		view.cursor = 0;

	return { entries: entries };
};

//Decide what to draw from the current (possibly freshly drained) verdicts and
//compact instances. Never mutates the source arrays: only the per-frame
//renderable gets a filtered copy of its instance list.
OcclusionCuller.prototype._buildVisibleList = function(view, frame, entries)
{
	var filtered = [];
	view.hidden = 0;

	for(var i = 0; i < entries.length; ++i)
	{
		var entry = entries[i];
		var rc = entry.rc;

		if(entry.kind === "plain")
		{
			filtered.push(rc);
			continue;
		}

		if(entry.kind === "single")
		{
			if(this._isHidden(entry.record, view, frame))
			{
				view.hidden++;
				continue;
			}
			filtered.push(rc);
			continue;
		}

		//instanced: keep the visible models in their original order
		var kept = null;
		var any_hidden = false;
		for(var j = 0; j < entry.instances.length; ++j)
		{
			var instance = entry.instances[j];
			if(instance.record && this._isHidden(instance.record, view, frame))
			{
				view.hidden++;
				any_hidden = true;
				if(!kept)
					kept = entry.instances.slice(0, j).map(function(e) { return e.model; });
				continue;
			}
			if(kept)
				kept.push(instance.model);
		}

		if(!any_hidden)
			filtered.push(rc);
		else if(kept && kept.length)
		{
			//never touch the source array, only the per-frame renderable
			rc.instances = flattenInstances(kept);
			filtered.push(rc);
		}
		//a compacted list that ends up empty means nothing to draw
	}

	return filtered;
};

//A record hides only when its last resolved verdict was measured for this
//exact frame's revision, camera, viewport and world bounds. A new query in
//flight does not cancel the verdict it is refreshing: the object stays hidden
//while it is re-tested, and pops back when a visible result resolves.
OcclusionCuller.prototype._isHidden = function(record, view, frame)
{
	if(!record || record.state !== "hidden")
		return false;
	if(record.state_revision !== view.revision)
		return false;
	if(!record.state_camera_sig || !numbersEqual(record.state_camera_sig, frame.camera_sig))
		return false;
	if(!record.state_viewport_sig || !numbersEqual(record.state_viewport_sig, frame.viewport_sig))
		return false;
	if(record.state_target !== frame.target_sig)
		return false;
	if(!record.state_bbox || !record.current_bbox || !bboxEqual(record.state_bbox, record.current_bbox))
		return false;
	if(record.skip_query)
		return false;
	return true;
};

//Schedule queries within the per-view budget. Every candidate is tested every
//frame: a hidden one is re-tested so it comes back once its geometry moves
//away, a visible one is re-tested so it can become hidden. The cursor rotates
//over the stable order, so when the budget is smaller than the candidate count
//every candidate eventually gets its turn.
OcclusionCuller.prototype._scheduleQueries = function(view, frame, built_entries, camera, shader, proxy_mesh)
{
	if(!shader || !proxy_mesh)
		return;

	//collect the queryable records and the bounds they were measured against
	var candidate_map = new Map();
	for(var i = 0; i < built_entries.length; ++i)
	{
		var entry = built_entries[i];
		if(entry.kind === "single")
			candidate_map.set(entry.record.key, { record: entry.record, bbox: entry.bbox });
		else if(entry.kind === "instanced")
		{
			for(var j = 0; j < entry.instances.length; ++j)
			{
				var instance = entry.instances[j];
				if(instance.record && instance.bbox)
					candidate_map.set(instance.record.key, { record: instance.record, bbox: instance.bbox });
			}
		}
	}

	if(!candidate_map.size)
		return;

	this._setQueryState(false);

	var budget = this.maxQueries;
	var order = view.order;
	var total = order.length;
	var scanned = 0;
	while(total > 0 && scanned < total && view.outstanding < budget)
	{
		var index = view.cursor % total;
		var candidate_key = order[index];
		scanned++;
		view.cursor = (index + 1) % total;

		var candidate = candidate_map.get(candidate_key);
		if(!candidate)
			continue;
		var record = candidate.record;
		if(!record || record.pending || record.skip_query)
			continue;
		if(this._issueQuery(record, candidate.bbox, shader, proxy_mesh, camera, frame, view))
			view.issued++;
	}
};

OcclusionCuller.prototype._evaluateCandidate = function(view, frame, node, slot, instance_index, bbox, camera)
{
	var key = this._nodeId(node) + "|" + slot + "|" + instance_index;
	//the record is never more than a few keys, but plain objects keep it cheap
	var record = view.records.get(key);
	if(!record)
	{
		record = {
			key: key,
			node: node,
			slot: slot,
			instance: instance_index,
			//the last resolved verdict and the signature it belongs to. A
			//verdict is only applied when its signature matches the frame.
			state: "visible",
			state_revision: null,
			state_camera_sig: null,
			state_viewport_sig: null,
			state_target: null,
			state_bbox: null,
			pending: false,
			query: null,
			issued_revision: null,
			issued_camera_sig: null,
			issued_viewport_sig: null,
			issued_target: null,
			issued_bbox: null,
			skip_query: false
		};
		view.records.set(key, record);
	}

	var skip_query = this._cameraInside(camera, bbox) || this._crossesNearPlane(camera, bbox);
	record.current_bbox = bbox;
	record.skip_query = skip_query;

	return record;
};

OcclusionCuller.prototype._issueQuery = function(record, bbox, shader, proxy_mesh, camera, frame, view)
{
	var gl = this.gl;
	var query = null;
	try
	{
		query = gl.createQuery();
	}
	catch(e)
	{
		query = null;
	}
	if(!query)
		return false;

	try
	{
		gl.beginQuery(gl.ANY_SAMPLES_PASSED_CONSERVATIVE, query);
		this._drawProxy(shader, proxy_mesh, camera, bbox);
		gl.endQuery(gl.ANY_SAMPLES_PASSED_CONSERVATIVE);
	}
	catch(e)
	{
		try
		{
			gl.endQuery(gl.ANY_SAMPLES_PASSED_CONSERVATIVE);
		}
		catch(e2) {}
		try
		{
			gl.deleteQuery(query);
		}
		catch(e3) {}
		return false;
	}

	record.query = query;
	record.pending = true;
	record.issued_bbox = bbox;
	record.issued_camera_sig = frame.camera_sig;
	record.issued_viewport_sig = frame.viewport_sig;
	record.issued_target = frame.target_sig;
	record.issued_revision = view.revision;
	view.outstanding++;

	return true;
};

})( typeof(window) != "undefined" ? window : (typeof(self) != "undefined" ? self : global ) );
