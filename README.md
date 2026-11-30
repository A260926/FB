rendeer.js
=========

Rendeer.js is a lightweight 3D scene graph library, meant to be used in 3D web apps and games. It is meant to be flexible and easy to tweak.
It used the library [litegl.js](https://github.com/jagenjo/litegl.js) as a low level layer for WebGL.

It comes with some common useful classes like:

* Scene and SceneNode
* Camera
* Renderer
* Light with shadowmaps
* SkeletalAnimation
* Animation tracks
* Morph Targets
* Ray picking

And because it uses litegl you have all the basic ones (Mesh, Shader and Texture).

Demo
-----

Check the examples folder to see the examples, or visit [this website](http://tamats.com/projects/rendeer2/examples).

There is a boilerplate to create an application in the folder boilerlate/

Usage
-----

Here is a brief example of how to use it, but I totally encourage to read the more detailed [starter guide](https://github.com/jagenjo/rendeer.js/blob/master/guides/README.md) stored in the guides folder, or to check the boilerplate provided, and finally check the documentation for better understanding of the API.

First include the library and dependencies
```html
<script src="js/gl-matrix-min.js"></script>
<script src="js/litegl.js"></script>
<script src="js/rendeer.js"></script>
```

Create the scene
```js
var scene = new RD.Scene();
```


Create the renderer
```js
var context = GL.create({width: window.innerWidth, height:window.innerHeight});
var renderer = new RD.Renderer(context);
```

Attach to DOM
```js
document.body.appendChild(renderer.canvas);
```

Get user input
```js
gl.captureMouse();
renderer.context.onmousedown = function(e) { ... }
renderer.context.onmousemove = function(e) { ... }

gl.captureKeys();
renderer.context.onkey = function(e) { ... }
```

Set camera
```js
var camera = new RD.Camera();
camera.perspective( 45, gl.canvas.width / gl.canvas.height, 1, 1000 );
camera.lookAt( [100,100,100],[0,0,0],[0,1,0] );
```

Create and register mesh
```js
var mesh = GL.Mesh.fromURL("data/mesh.obj");
renderer.meshes["mymesh"] = mesh;
```

Create a material and register it
```js
var mat = new RD.Material();
mat.textures.albedo = "mytexture.png";
mat.register("mymaterial");
```

Add a node to the scene
```js
var node = new RD.SceneNode();
node.color = [1,0,0,1];
node.mesh = "mymesh";
node.position = [0,0,0];
node.scale([10,10,10]);
node.material = mat.name;
scene.root.addChild(node);
```

Create main loop
```js
requestAnimationFrame(animate);
function animate() {
	requestAnimationFrame( animate );

	last = now;
	now = getTime();
	var dt = (now - last) * 0.001;
	renderer.render(scene, camera);
	scene.update(dt);
}
```

Documentation
-------------
The doc folder contains the documentation. For info about [glMatrix](http://glmatrix.com) check the documentation in its website.

Occlusion culling (WebGL2)
--------------------------

`src/rendeer-occlusion.js` adds an optional WebGL2 occlusion culler. It hides
rigid opaque objects that are behind other geometry without waiting for the GPU:
it renders the depth of the objects flagged as occluders, issues
`ANY_SAMPLES_PASSED_CONSERVATIVE` queries for the rest and keeps drawing the
visible candidates, so results only start filtering on a later frame.

```html
<script src="js/rendeer.js"></script>
<script src="js/rendeer-occlusion.js"></script>
```

```js
var renderer = new RD.Renderer(gl);
var culler = new RD.OcclusionCuller(renderer, { maxQueries: 64 });
renderer.occlusion_culler = culler;

// once per view, and every time your set of occluders changes
culler.setView("main", occluder_revision);

function animate() {
	requestAnimationFrame(animate);
	renderer.render(scene, camera);
	var stats = culler.getStats("main"); // { pending, issued, hidden }
}
```

Mark the meshes that should write the occlusion depth with
`node.flags.occluder = true`. Only ordinary opaque rigid triangle meshes can be
occluders; objects with `blend`, `skin`, `morph` targets or an instance array
are never used as occluders, and unsupported candidates simply stay visible.

### Lifetime

* `setView(key, revision)` selects the current view. Increment `revision`
  whenever the occluders change; results from a previous revision are ignored.
* `getStats(key)` reports the last render of a view: `issued` and `hidden` count
  this render, `pending` is the number of queries still outstanding. An unknown
  or empty view returns zeros.
* `releaseView(key)` drops every query and result of one view. Call it as many
  times as you like; the view can be used again afterwards.
* `dispose()` frees every outstanding query and the helper resources. It is safe
  to call repeatedly and the culler remains usable.

Queries are tracked per view by source node, primitive slot and original
instance index, never by the per-frame `Renderable.id`. Each view keeps at most
`maxQueries` queries in flight (positive integer, default 64) and re-tests
candidates in a stable round-robin, so a hidden object is tested again and
reappears when it moves into view.

Without a culler attached `Renderer.render` behaves exactly as before.
`OcclusionCuller` only supports the native forward path: rendering with a custom
pipeline while one is attached throws. On WebGL1 every candidate stays visible
and no query state is touched.

The headless example (`node examples/headless-occlusion.cjs out.json`) and the
tests (`tests/occlusion.test.cjs`, run through `task_support/run.sh target`) use
a recording WebGL2 device, so they need no window or GPU.

Utils
-----

It includes several commands in the utils folder to generate doc, check errors and build minifyed version.


Feedback
--------

You can write any feedback to javi.agenjo@gmail.com
