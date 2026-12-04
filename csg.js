// Constructive Solid Geometry (CSG) is a modeling technique that uses Boolean
// operations like union and intersection to combine 3D solids. This library
// implements CSG operations on meshes elegantly and concisely using BSP trees,
// and is meant to serve as an easily understandable implementation of the
// algorithm. All edge cases involving overlapping coplanar polygons in both
// solids are correctly handled.
// 
// Example usage:
// 
//     var cube = CSG.cube();
//     var sphere = CSG.sphere({ radius: 1.3 });
//     var polygons = cube.subtract(sphere).toPolygons();
// 
// ## Implementation Details
// 
// All CSG operations are implemented in terms of two functions, `clipTo()` and
// `invert()`, which remove parts of a BSP tree inside another BSP tree and swap
// solid and empty space, respectively. To find the union of `a` and `b`, we
// want to remove everything in `a` inside `b` and everything in `b` inside `a`,
// then combine polygons from `a` and `b` into one solid:
// 
//     a.clipTo(b);
//     b.clipTo(a);
//     a.build(b.allPolygons());
// 
// The only tricky part is handling overlapping coplanar polygons in both trees.
// The code above keeps both copies, but we need to keep them in one tree and
// remove them in the other tree. To remove them from `b` we can clip the
// inverse of `b` against `a`. The code for union now looks like this:
// 
//     a.clipTo(b);
//     b.clipTo(a);
//     b.invert();
//     b.clipTo(a);
//     b.invert();
//     a.build(b.allPolygons());
// 
// Subtraction and intersection naturally follow from set operations. If
// union is `A | B`, subtraction is `A - B = ~(~A | B)` and intersection is
// `A & B = ~(~A | ~B)` where `~` is the complement operator.
// 
// ## License
// 
// Copyright (c) 2011 Evan Wallace (http://madebyevan.com/), under the MIT license.

// # class CSG

// Holds a binary space partition tree representing a 3D solid. Two solids can
// be combined using the `union()`, `subtract()`, and `intersect()` methods.

CSG = function() {
  this.polygons = [];
};

// Construct a CSG solid from a list of `CSG.Polygon` instances.
CSG.fromPolygons = function(polygons) {
  var csg = new CSG();
  csg.polygons = polygons;
  return csg;
};

CSG.prototype = {
  clone: function() {
    var csg = new CSG();
    csg.polygons = this.polygons.map(function(p) { return p.clone(); });
    return csg;
  },

  toPolygons: function() {
    return this.polygons;
  },

  // Return a new CSG solid representing space in either this solid or in the
  // solid `csg`. Neither this solid nor the solid `csg` are modified.
  // 
  //     A.union(B)
  // 
  //     +-------+            +-------+
  //     |       |            |       |
  //     |   A   |            |       |
  //     |    +--+----+   =   |       +----+
  //     +----+--+    |       +----+       |
  //          |   B   |            |       |
  //          |       |            |       |
  //          +-------+            +-------+
  // 
  union: function(csg) {
    var a = new CSG.Node(this.clone().polygons);
    var b = new CSG.Node(csg.clone().polygons);
    a.clipTo(b);
    b.clipTo(a);
    b.invert();
    b.clipTo(a);
    b.invert();
    a.build(b.allPolygons());
    return CSG.fromPolygons(a.allPolygons());
  },

  // Return a new CSG solid representing space in this solid but not in the
  // solid `csg`. Neither this solid nor the solid `csg` are modified.
  // 
  //     A.subtract(B)
  // 
  //     +-------+            +-------+
  //     |       |            |       |
  //     |   A   |            |       |
  //     |    +--+----+   =   |    +--+
  //     +----+--+    |       +----+
  //          |   B   |
  //          |       |
  //          +-------+
  // 
  subtract: function(csg) {
    var a = new CSG.Node(this.clone().polygons);
    var b = new CSG.Node(csg.clone().polygons);
    a.invert();
    a.clipTo(b);
    b.clipTo(a);
    b.invert();
    b.clipTo(a);
    b.invert();
    a.build(b.allPolygons());
    a.invert();
    return CSG.fromPolygons(a.allPolygons());
  },

  // Return a new CSG solid representing space both this solid and in the
  // solid `csg`. Neither this solid nor the solid `csg` are modified.
  // 
  //     A.intersect(B)
  // 
  //     +-------+
  //     |       |
  //     |   A   |
  //     |    +--+----+   =   +--+
  //     +----+--+    |       +--+
  //          |   B   |
  //          |       |
  //          +-------+
  // 
  intersect: function(csg) {
    var a = new CSG.Node(this.clone().polygons);
    var b = new CSG.Node(csg.clone().polygons);
    a.invert();
    b.clipTo(a);
    b.invert();
    a.clipTo(b);
    b.clipTo(a);
    a.build(b.allPolygons());
    a.invert();
    return CSG.fromPolygons(a.allPolygons());
  },

  // Return a new CSG solid with solid and empty space switched. This solid is
  // not modified.
  inverse: function() {
    var csg = this.clone();
    csg.polygons.map(function(p) { p.flip(); });
    return csg;
  }
};

// Construct an axis-aligned solid cuboid. Optional parameters are `center` and
// `radius`, which default to `[0, 0, 0]` and `[1, 1, 1]`. The radius can be
// specified using a single number or a list of three numbers, one for each axis.
// 
// Example code:
// 
//     var cube = CSG.cube({
//       center: [0, 0, 0],
//       radius: 1
//     });
CSG.cube = function(options) {
  options = options || {};
  var c = new CSG.Vector(options.center || [0, 0, 0]);
  var r = !options.radius ? [1, 1, 1] : options.radius.length ?
           options.radius : [options.radius, options.radius, options.radius];
  return CSG.fromPolygons([
    [[0, 4, 6, 2], [-1, 0, 0]],
    [[1, 3, 7, 5], [+1, 0, 0]],
    [[0, 1, 5, 4], [0, -1, 0]],
    [[2, 6, 7, 3], [0, +1, 0]],
    [[0, 2, 3, 1], [0, 0, -1]],
    [[4, 5, 7, 6], [0, 0, +1]]
  ].map(function(info) {
    return new CSG.Polygon(info[0].map(function(i) {
      var pos = new CSG.Vector(
        c.x + r[0] * (2 * !!(i & 1) - 1),
        c.y + r[1] * (2 * !!(i & 2) - 1),
        c.z + r[2] * (2 * !!(i & 4) - 1)
      );
      return new CSG.Vertex(pos, new CSG.Vector(info[1]));
    }));
  }));
};

// Construct a solid sphere. Optional parameters are `center`, `radius`,
// `slices`, and `stacks`, which default to `[0, 0, 0]`, `1`, `16`, and `8`.
// The `slices` and `stacks` parameters control the tessellation along the
// longitude and latitude directions.
// 
// Example usage:
// 
//     var sphere = CSG.sphere({
//       center: [0, 0, 0],
//       radius: 1,
//       slices: 16,
//       stacks: 8
//     });
CSG.sphere = function(options) {
  options = options || {};
  var c = new CSG.Vector(options.center || [0, 0, 0]);
  var r = options.radius || 1;
  var slices = options.slices || 16;
  var stacks = options.stacks || 8;
  var polygons = [], vertices;
  function vertex(theta, phi) {
    theta *= Math.PI * 2;
    phi *= Math.PI;
    var dir = new CSG.Vector(
      Math.cos(theta) * Math.sin(phi),
      Math.cos(phi),
      Math.sin(theta) * Math.sin(phi)
    );
    vertices.push(new CSG.Vertex(c.plus(dir.times(r)), dir));
  }
  for (var i = 0; i < slices; i++) {
    for (var j = 0; j < stacks; j++) {
      vertices = [];
      vertex(i / slices, j / stacks);
      if (j > 0) vertex((i + 1) / slices, j / stacks);
      if (j < stacks - 1) vertex((i + 1) / slices, (j + 1) / stacks);
      vertex(i / slices, (j + 1) / stacks);
      polygons.push(new CSG.Polygon(vertices));
    }
  }
  return CSG.fromPolygons(polygons);
};

// Construct a solid cylinder. Optional parameters are `start`, `end`,
// `radius`, and `slices`, which default to `[0, -1, 0]`, `[0, 1, 0]`, `1`, and
// `16`. The `slices` parameter controls the tessellation.
// 
// Example usage:
// 
//     var cylinder = CSG.cylinder({
//       start: [0, -1, 0],
//       end: [0, 1, 0],
//       radius: 1,
//       slices: 16
//     });
CSG.cylinder = function(options) {
  options = options || {};
  var s = new CSG.Vector(options.start || [0, -1, 0]);
  var e = new CSG.Vector(options.end || [0, 1, 0]);
  var ray = e.minus(s);
  var r = options.radius || 1;
  var slices = options.slices || 16;
  var axisZ = ray.unit(), isY = (Math.abs(axisZ.y) > 0.5);
  var axisX = new CSG.Vector(isY, !isY, 0).cross(axisZ).unit();
  var axisY = axisX.cross(axisZ).unit();
  var start = new CSG.Vertex(s, axisZ.negated());
  var end = new CSG.Vertex(e, axisZ.unit());
  var polygons = [];
  function point(stack, slice, normalBlend) {
    var angle = slice * Math.PI * 2;
    var out = axisX.times(Math.cos(angle)).plus(axisY.times(Math.sin(angle)));
    var pos = s.plus(ray.times(stack)).plus(out.times(r));
    var normal = out.times(1 - Math.abs(normalBlend)).plus(axisZ.times(normalBlend));
    return new CSG.Vertex(pos, normal);
  }
  for (var i = 0; i < slices; i++) {
    var t0 = i / slices, t1 = (i + 1) / slices;
    polygons.push(new CSG.Polygon([start, point(0, t0, -1), point(0, t1, -1)]));
    polygons.push(new CSG.Polygon([point(0, t1, 0), point(0, t0, 0), point(1, t0, 0), point(1, t1, 0)]));
    polygons.push(new CSG.Polygon([end, point(1, t1, 1), point(1, t0, 1)]));
  }
  return CSG.fromPolygons(polygons);
};

// # class Vector

// Represents a 3D vector.
// 
// Example usage:
// 
//     new CSG.Vector(1, 2, 3);
//     new CSG.Vector([1, 2, 3]);
//     new CSG.Vector({ x: 1, y: 2, z: 3 });

CSG.Vector = function(x, y, z) {
  if (arguments.length == 3) {
    this.x = x;
    this.y = y;
    this.z = z;
  } else if ('x' in x) {
    this.x = x.x;
    this.y = x.y;
    this.z = x.z;
  } else {
    this.x = x[0];
    this.y = x[1];
    this.z = x[2];
  }
};

CSG.Vector.prototype = {
  clone: function() {
    return new CSG.Vector(this.x, this.y, this.z);
  },

  negated: function() {
    return new CSG.Vector(-this.x, -this.y, -this.z);
  },

  plus: function(a) {
    return new CSG.Vector(this.x + a.x, this.y + a.y, this.z + a.z);
  },

  minus: function(a) {
    return new CSG.Vector(this.x - a.x, this.y - a.y, this.z - a.z);
  },

  times: function(a) {
    return new CSG.Vector(this.x * a, this.y * a, this.z * a);
  },

  dividedBy: function(a) {
    return new CSG.Vector(this.x / a, this.y / a, this.z / a);
  },

  dot: function(a) {
    return this.x * a.x + this.y * a.y + this.z * a.z;
  },

  lerp: function(a, t) {
    return this.plus(a.minus(this).times(t));
  },

  length: function() {
    return Math.sqrt(this.dot(this));
  },

  unit: function() {
    return this.dividedBy(this.length());
  },

  cross: function(a) {
    return new CSG.Vector(
      this.y * a.z - this.z * a.y,
      this.z * a.x - this.x * a.z,
      this.x * a.y - this.y * a.x
    );
  }
};

// # class Vertex

// Represents a vertex of a polygon. Use your own vertex class instead of this
// one to provide additional features like texture coordinates and vertex
// colors. Custom vertex classes need to provide a `pos` property and `clone()`,
// `flip()`, and `interpolate()` methods that behave analogous to the ones
// defined by `CSG.Vertex`. This class provides `normal` so convenience
// functions like `CSG.sphere()` can return a smooth vertex normal, but `normal`
// is not used anywhere else.
//
// In addition to `pos` and `normal`, a corner may carry:
//
// - `uv`: a texture coordinate pair `[u, v]` (also accepts `{u, v}`,
//   `{x, y}`, or a `CSG.Vector`);
// - `color`: a four-channel linear color `[r, g, b, a]` (also accepts
//   `{r, g, b, a}`, with alpha defaulting to `1`).
//
// Both attributes are stored **per polygon corner**. The BSP never merges
// corners by position, so a spatial point shared by two faces that have a UV
// seam or different materials keeps both sets of values. Attributes may be
// absent (`null`); when a new corner is created on an input edge it inherits
// an attribute only when *both* endpoints of that edge have it, and is left
// without it otherwise.

CSG.Vertex = function(pos, normal, uv, color) {
  // Also accept `new CSG.Vertex({ pos: ..., normal: ..., uv: ..., color: ... })`
  // and `new CSG.Vertex(pos, normal, { uv: ..., color: ... })`.
  if (arguments.length === 1 && pos != null && typeof pos === 'object' &&
      !Array.isArray(pos) && 'pos' in pos) {
    var options = pos;
    pos = options.pos;
    normal = options.normal;
    uv = options.uv;
    color = options.color;
  } else if (uv != null && typeof uv === 'object' && !Array.isArray(uv) &&
             ('uv' in uv || 'color' in uv)) {
    var attrs = uv;
    uv = attrs.uv;
    color = attrs.color;
  }
  this.pos = new CSG.Vector(pos);
  this.normal = normal == null ? null : new CSG.Vector(normal);
  this.uv = CSG.normalizeUV(uv);
  this.color = CSG.normalizeColor(color);
};

// Normalize a UV value to a fresh `[u, v]` array, or `null` when absent.
CSG.normalizeUV = function(value) {
  if (value == null) return null;
  if (Array.isArray(value)) {
    return [CSG.toNumber(value[0]), CSG.toNumber(value[1])];
  }
  if (typeof value === 'object') {
    if ('u' in value || 'v' in value) {
      return [CSG.toNumber(value.u), CSG.toNumber(value.v)];
    }
    // `CSG.Vector` or `{ x, y }`.
    return [CSG.toNumber(value.x), CSG.toNumber(value.y)];
  }
  return null;
};

// Normalize a color value to a fresh `[r, g, b, a]` array, or `null` when
// absent. Three-channel arrays/objects get an alpha of `1`.
CSG.normalizeColor = function(value) {
  if (value == null) return null;
  if (Array.isArray(value)) {
    return [
      CSG.toNumber(value[0]),
      CSG.toNumber(value[1]),
      CSG.toNumber(value[2]),
      value.length > 3 ? CSG.toNumber(value[3]) : 1
    ];
  }
  if (typeof value === 'object') {
    return [
      CSG.toNumber(value.r),
      CSG.toNumber(value.g),
      CSG.toNumber(value.b),
      value.a === undefined ? 1 : CSG.toNumber(value.a)
    ];
  }
  return null;
};

// Coerce an attribute component to a finite number (missing/garbage becomes
// `0`, matching the way a missing attribute reads in a shader).
CSG.toNumber = function(value) {
  var n = typeof value === 'number' ? value : Number(value);
  return isFinite(n) ? n : 0;
};

// Linearly interpolate a vector-valued corner attribute (UV or RGBA color).
// The attribute is produced only when both endpoints carry it; if either end
// is missing the new corner is missing it too.
CSG.lerpAttribute = function(a, b, t) {
  if (a == null || b == null) return null;
  var result = new Array(a.length);
  for (var i = 0; i < a.length; i++) {
    result[i] = a[i] + (b[i] - a[i]) * t;
  }
  return result;
};

CSG.Vertex.prototype = {
  clone: function() {
    return new CSG.Vertex(
      this.pos.clone(),
      this.normal ? this.normal.clone() : null,
      this.uv == null ? null : CSG.normalizeUV(this.uv),
      this.color == null ? null : CSG.normalizeColor(this.color)
    );
  },

  // Invert all orientation-specific data (e.g. vertex normal). Called when the
  // orientation of a polygon is flipped. UV and color are corner identity
  // data rather than orientation data: reversing the loop and negating the
  // normals does not move a corner, so its UV and RGBA values stay attached to
  // the same corner.
  flip: function() {
    if (this.normal) this.normal = this.normal.negated();
  },

  // Create a new vertex between this vertex and `other` by linearly
  // interpolating all properties using a parameter of `t`. Position and
  // normal use the original rules; UV and linear RGBA color are interpolated
  // only when both endpoints have the attribute (see `CSG.lerpAttribute`).
  interpolate: function(other, t) {
    var uv = (this.uv != null && other.uv != null)
      ? CSG.lerpAttribute(CSG.normalizeUV(this.uv), CSG.normalizeUV(other.uv), t)
      : null;
    var color = (this.color != null && other.color != null)
      ? CSG.lerpAttribute(CSG.normalizeColor(this.color), CSG.normalizeColor(other.color), t)
      : null;
    return new CSG.Vertex(
      this.pos.lerp(other.pos, t),
      this.normal.lerp(other.normal, t),
      uv,
      color
    );
  }
};

// # class Plane

// Represents a plane in 3D space.

CSG.Plane = function(normal, w) {
  this.normal = normal;
  this.w = w;
};

// `CSG.Plane.EPSILON` is the tolerance used by `splitPolygon()` to decide if a
// point is on the plane.
CSG.Plane.EPSILON = 1e-5;

CSG.Plane.fromPoints = function(a, b, c) {
  var n = b.minus(a).cross(c.minus(a)).unit();
  return new CSG.Plane(n, n.dot(a));
};

CSG.Plane.prototype = {
  clone: function() {
    return new CSG.Plane(this.normal.clone(), this.w);
  },

  flip: function() {
    this.normal = this.normal.negated();
    this.w = -this.w;
  },

  // Split `polygon` by this plane if needed, then put the polygon or polygon
  // fragments in the appropriate lists. Coplanar polygons go into either
  // `coplanarFront` or `coplanarBack` depending on their orientation with
  // respect to this plane. Polygons in front or in back of this plane go into
  // either `front` or `back`.
  splitPolygon: function(polygon, coplanarFront, coplanarBack, front, back) {
    var COPLANAR = 0;
    var FRONT = 1;
    var BACK = 2;
    var SPANNING = 3;

    // Classify each point as well as the entire polygon into one of the above
    // four classes.
    var polygonType = 0;
    var types = [];
    for (var i = 0; i < polygon.vertices.length; i++) {
      var t = this.normal.dot(polygon.vertices[i].pos) - this.w;
      var type = (t < -CSG.Plane.EPSILON) ? BACK : (t > CSG.Plane.EPSILON) ? FRONT : COPLANAR;
      polygonType |= type;
      types.push(type);
    }

    // Put the polygon in the correct list, splitting it when necessary.
    switch (polygonType) {
      case COPLANAR:
        (this.normal.dot(polygon.plane.normal) > 0 ? coplanarFront : coplanarBack).push(polygon);
        break;
      case FRONT:
        front.push(polygon);
        break;
      case BACK:
        back.push(polygon);
        break;
      case SPANNING:
        var f = [], b = [];
        for (var i = 0; i < polygon.vertices.length; i++) {
          var j = (i + 1) % polygon.vertices.length;
          var ti = types[i], tj = types[j];
          var vi = polygon.vertices[i], vj = polygon.vertices[j];
          if (ti != BACK) f.push(vi);
          if (ti != FRONT) b.push(ti != BACK ? vi.clone() : vi);
          if ((ti | tj) == SPANNING) {
            var t = (this.w - this.normal.dot(vi.pos)) / this.normal.dot(vj.pos.minus(vi.pos));
            var v = vi.interpolate(vj, t);
            f.push(v);
            b.push(v.clone());
          }
        }
        if (f.length >= 3) front.push(CSG.Polygon.withVertices(polygon, f));
        if (b.length >= 3) back.push(CSG.Polygon.withVertices(polygon, b));
        break;
    }
  }
};

// # class Polygon

// Represents a convex polygon. The vertices used to initialize a polygon must
// be coplanar and form a convex loop. They do not have to be `CSG.Vertex`
// instances but they must behave similarly (duck typing can be used for
// customization).
// 
// Each convex polygon has a `shared` property, which is shared between all
// polygons that are clones of each other or were split from the same polygon.
// This can be used to define per-polygon properties (such as surface color).

CSG.Polygon = function(vertices, shared) {
  this.vertices = vertices;
  this.shared = shared;
  this.plane = CSG.Plane.fromPoints(vertices[0].pos, vertices[1].pos, vertices[2].pos);
};

// Create a split/clone fragment of `polygon` with replacement vertices while
// carrying over the per-polygon `shared` data and any direct `materialId`.
CSG.Polygon.withVertices = function(polygon, vertices) {
  var fragment = new CSG.Polygon(vertices, polygon.shared);
  if (polygon.materialId !== undefined) fragment.materialId = polygon.materialId;
  return fragment;
};

CSG.Polygon.prototype = {
  clone: function() {
    var vertices = this.vertices.map(function(v) { return v.clone(); });
    var polygon = new CSG.Polygon(vertices, this.shared);
    if (this.materialId !== undefined) polygon.materialId = this.materialId;
    return polygon;
  },

  flip: function() {
    this.vertices.reverse().map(function(v) { v.flip(); });
    this.plane.flip();
  }
};

// # class Node

// Holds a node in a BSP tree. A BSP tree is built from a collection of polygons
// by picking a polygon to split along. That polygon (and all other coplanar
// polygons) are added directly to that node and the other polygons are added to
// the front and/or back subtrees. This is not a leafy BSP tree since there is
// no distinction between internal and leaf nodes.

CSG.Node = function(polygons) {
  this.plane = null;
  this.front = null;
  this.back = null;
  this.polygons = [];
  if (polygons) this.build(polygons);
};

CSG.Node.prototype = {
  clone: function() {
    var node = new CSG.Node();
    node.plane = this.plane && this.plane.clone();
    node.front = this.front && this.front.clone();
    node.back = this.back && this.back.clone();
    node.polygons = this.polygons.map(function(p) { return p.clone(); });
    return node;
  },

  // Convert solid space to empty space and empty space to solid space.
  invert: function() {
    for (var i = 0; i < this.polygons.length; i++) {
      this.polygons[i].flip();
    }
    this.plane.flip();
    if (this.front) this.front.invert();
    if (this.back) this.back.invert();
    var temp = this.front;
    this.front = this.back;
    this.back = temp;
  },

  // Recursively remove all polygons in `polygons` that are inside this BSP
  // tree.
  clipPolygons: function(polygons) {
    if (!this.plane) return polygons.slice();
    var front = [], back = [];
    for (var i = 0; i < polygons.length; i++) {
      this.plane.splitPolygon(polygons[i], front, back, front, back);
    }
    if (this.front) front = this.front.clipPolygons(front);
    if (this.back) back = this.back.clipPolygons(back);
    else back = [];
    return front.concat(back);
  },

  // Remove all polygons in this BSP tree that are inside the other BSP tree
  // `bsp`.
  clipTo: function(bsp) {
    this.polygons = bsp.clipPolygons(this.polygons);
    if (this.front) this.front.clipTo(bsp);
    if (this.back) this.back.clipTo(bsp);
  },

  // Return a list of all polygons in this BSP tree.
  allPolygons: function() {
    var polygons = this.polygons.slice();
    if (this.front) polygons = polygons.concat(this.front.allPolygons());
    if (this.back) polygons = polygons.concat(this.back.allPolygons());
    return polygons;
  },

  // Build a BSP tree out of `polygons`. When called on an existing tree, the
  // new polygons are filtered down to the bottom of the tree and become new
  // nodes there. Each set of polygons is partitioned using the first polygon
  // (no heuristic is used to pick a good split).
  build: function(polygons) {
    if (!polygons.length) return;
    if (!this.plane) this.plane = polygons[0].plane.clone();
    var front = [], back = [];
    for (var i = 0; i < polygons.length; i++) {
      this.plane.splitPolygon(polygons[i], this.polygons, this.polygons, front, back);
    }
    if (front.length) {
      if (!this.front) this.front = new CSG.Node();
      this.front.build(front);
    }
    if (back.length) {
      if (!this.back) this.back = new CSG.Node();
      this.back.build(back);
    }
  }
};

// # Indexed mesh export

// Triangulate a convex polygon with a fan (`v0, vi, vi+1`), preserving the
// polygon's winding. Returns an array of triangles, each an array of three
// `CSG.Vertex` corner references.

CSG.triangulatePolygon = function(polygon) {
  var vertices = polygon.vertices;
  var triangles = [];
  for (var i = 1; i + 1 < vertices.length; i++) {
    triangles.push([vertices[0], vertices[i], vertices[i + 1]]);
  }
  return triangles;
};

// Resolve the material id of a polygon. The BSP keeps `polygon.shared`
// reference through every split and clone, so the convention used when
// building the input survives all Booleans:
//
// - `shared = { materialId: 7 }` (also accepts `material`, `materialIndex`,
//   or `id`),
// - `shared = 7` / `shared = 'groove'` (the shared object itself is the id),
// - `polygon.materialId` as a direct shortcut,
// - otherwise material `0`.

CSG.materialIdOf = function(polygon) {
  if (polygon.materialId !== undefined && polygon.materialId !== null) {
    return polygon.materialId;
  }
  var shared = polygon.shared;
  if (shared == null) return 0;
  if (typeof shared === 'number' || typeof shared === 'string') return shared;
  if (typeof shared === 'object') {
    if (shared.materialId !== undefined && shared.materialId !== null) return shared.materialId;
    if (shared.material !== undefined && shared.material !== null) return shared.material;
    if (shared.materialIndex !== undefined && shared.materialIndex !== null) return shared.materialIndex;
    if (shared.id !== undefined && shared.id !== null) return shared.id;
  }
  return 0;
};

// Export polygons to an indexed triangle mesh ready for `drawElements`.
//
// Corners are deduplicated by the full corner identity — position, normal,
// whether UV/color are present, and their exact values — so a spatial point
// shared by a UV seam, a hard edge, or two materials keeps separate indices
// whenever any corner data differs. Triangles are emitted grouped by material
// id and `groups` gives contiguous index ranges per material for draw calls.
//
// Options:
//
// - `dedupe` (default `true`): share indices for identical corners; set to
//   `false` to give every corner its own index.
// - `precision`: optional decimal rounding applied only to the identity key
//   (the stored attribute values are never rounded). Defaults to exact
//   comparison.
//
// Returns:
//
//     {
//       positions:  Float32Array,  // xyz per vertex
//       normals:    Float32Array,  // xyz per vertex
//       uvs:        Float32Array,  // uv per vertex (0 where absent)
//       colors:     Float32Array,  // rgba per vertex (white where absent)
//       uvPresent:  Uint8Array,    // 1 per vertex with a real UV
//       colorPresent: Uint8Array,  // 1 per vertex with a real color
//       indices:    Uint16Array|Uint32Array,
//       indexType:  'Uint16Array' | 'Uint32Array',
//       vertices:   [ { index, position:[..], normal:[..], uv:[u,v]|null,
//                       color:[r,g,b,a]|null }, ... ], // canonical corners
//       triangles:  [ [i0, i1, i2], ... ],
//       triangleMaterials: [ materialId, ... ],         // per triangle
//       groups:     [ { materialId, start, count,
//                       triangleStart, triangleCount } ],
//       materials:  [ materialId, ... ],               // first-seen order
//       stats:      { polygons, triangles, corners, vertices }
//     }

CSG.exportIndexedMesh = function(polygons, options) {
  // Accept either a plain polygon array or a `CSG` solid (which exposes
  // `.polygons`).
  if (polygons != null && !Array.isArray(polygons) && Array.isArray(polygons.polygons)) {
    polygons = polygons.polygons;
  }
  options = options || {};
  var dedupe = options.dedupe !== false;
  var precision = options.precision;

  var positionData = [];
  var normalData = [];
  var uvData = [];
  var colorData = [];
  var uvPresence = [];
  var colorPresence = [];
  var records = [];
  var indexByKey = new Map();
  var indices = [];
  var triangles = [];
  var triangleMaterials = [];
  var groups = [];

  // Preserve first-seen material order while keeping each material's triangles
  // contiguous in the index buffer.
  var buckets = new Map();
  var cornerCount = 0;
  polygons.forEach(function(polygon) {
    var materialId = CSG.materialIdOf(polygon);
    if (!buckets.has(materialId)) {
      buckets.set(materialId, { materialId: materialId, polygons: [] });
    }
    buckets.get(materialId).polygons.push(polygon);
  });

  function keyComponent(value) {
    var rounded = precision == null ? value :
      Math.round(value * Math.pow(10, precision)) / Math.pow(10, precision);
    // `-0` and `0` are the same corner for rendering.
    return Object.is(rounded, -0) ? '0' : String(rounded);
  }

  function cornerKey(corner, uv, color) {
    var parts = [
      keyComponent(corner.pos.x), keyComponent(corner.pos.y), keyComponent(corner.pos.z)
    ];
    if (corner.normal) {
      parts.push(keyComponent(corner.normal.x), keyComponent(corner.normal.y), keyComponent(corner.normal.z));
    } else {
      parts.push('n/a', 'n/a', 'n/a');
    }
    parts.push(uv ? 'uv1' : 'uv0');
    if (uv) parts.push(keyComponent(uv[0]), keyComponent(uv[1]));
    parts.push(color ? 'col1' : 'col0');
    if (color) {
      parts.push(
        keyComponent(color[0]), keyComponent(color[1]),
        keyComponent(color[2]), keyComponent(color[3])
      );
    }
    return parts.join('|');
  }

  function intern(corner) {
    cornerCount++;
    // Normalize any supported attribute representation (arrays, {u,v},
    // {r,g,b,a}, CSG.Vector, ...) to plain numeric arrays; presence is the
    // null/non-null distinction.
    var uv = corner.uv == null ? null : CSG.normalizeUV(corner.uv);
    var color = corner.color == null ? null : CSG.normalizeColor(corner.color);
    var key = cornerKey(corner, uv, color);
    if (dedupe && indexByKey.has(key)) return indexByKey.get(key);
    var index = records.length;
    indexByKey.set(key, index);
    records.push({
      index: index,
      position: [corner.pos.x, corner.pos.y, corner.pos.z],
      normal: corner.normal ? [corner.normal.x, corner.normal.y, corner.normal.z] : null,
      uv: uv ? uv.slice() : null,
      color: color ? color.slice() : null
    });
    positionData.push(corner.pos.x, corner.pos.y, corner.pos.z);
    if (corner.normal) {
      normalData.push(corner.normal.x, corner.normal.y, corner.normal.z);
    } else {
      normalData.push(0, 0, 0);
    }
    if (uv) {
      uvData.push(uv[0], uv[1]);
      uvPresence.push(1);
    } else {
      uvData.push(0, 0);
      uvPresence.push(0);
    }
    if (color) {
      colorData.push(color[0], color[1], color[2], color[3]);
      colorPresence.push(1);
    } else {
      // Conventional neutral default for an attribute the corner does not have.
      colorData.push(1, 1, 1, 1);
      colorPresence.push(0);
    }
    return index;
  }

  buckets.forEach(function(bucket) {
    var indexStart = indices.length;
    var triangleStart = triangles.length;
    bucket.polygons.forEach(function(polygon) {
      var tris = CSG.triangulatePolygon(polygon);
      for (var i = 0; i < tris.length; i++) {
        var tri = tris[i];
        var a = intern(tri[0]);
        var b = intern(tri[1]);
        var c = intern(tri[2]);
        indices.push(a, b, c);
        triangles.push([a, b, c]);
        triangleMaterials.push(bucket.materialId);
      }
    });
    groups.push({
      materialId: bucket.materialId,
      start: indexStart,
      count: indices.length - indexStart,
      triangleStart: triangleStart,
      triangleCount: triangles.length - triangleStart
    });
  });

  var vertexCount = records.length;
  var IndexArray = vertexCount > 65535 ? Uint32Array : Uint16Array;
  var indexArray = new IndexArray(indices);
  groups.forEach(function(g) {
    // Byte offset for `gl.drawElements(mode, count, type, byteOffset)`.
    g.byteOffset = g.start * IndexArray.BYTES_PER_ELEMENT;
  });

  return {
    format: 'csg-indexed-mesh/1',
    positions: new Float32Array(positionData),
    normals: new Float32Array(normalData),
    uvs: new Float32Array(uvData),
    colors: new Float32Array(colorData),
    uvPresent: new Uint8Array(uvPresence),
    colorPresent: new Uint8Array(colorPresence),
    indices: indexArray,
    indexType: IndexArray.name,
    vertices: records,
    triangles: triangles,
    triangleMaterials: triangleMaterials,
    groups: groups,
    materials: Array.from(buckets.keys()),
    stats: {
      polygons: polygons.length,
      triangles: triangles.length,
      corners: cornerCount,
      vertices: vertexCount
    }
  };
};

// Convenience instance methods on `CSG` solids.
CSG.prototype.toIndexedMesh = function(options) {
  return CSG.exportIndexedMesh(this.polygons, options);
};
CSG.prototype.exportMesh = CSG.prototype.toIndexedMesh;
CSG.prototype.toMesh = CSG.prototype.toIndexedMesh;

// Static aliases: `CSG.toIndexedMesh(polygons|csg)` / `CSG.exportMesh(...)`.
CSG.toIndexedMesh = CSG.exportIndexedMesh;
CSG.exportMesh = CSG.exportIndexedMesh;
CSG.toMesh = CSG.exportIndexedMesh;

// Support CommonJS (`require('./csg.js')`) while keeping the file a plain
// browser script and safe to evaluate inside a `vm` context without a module
// system (the baseline harness loads it that way).
if (typeof module !== 'undefined' && module.exports) {
  module.exports = CSG;
}
