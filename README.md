# Three Subdivide

This modifier uses the [Loop](https://en.wikipedia.org/wiki/Loop_subdivision_surface) (Charles Loop, 1987) subdivision surface algorithm to smooth modern three.js [BufferGeometry](https://threejs.org/docs/?q=geometry#api/en/core/BufferGeometry).

## Examples

- <a href='https://stevinz.github.io/three-subdivide/LoopSubdivision.html'>Three.js Built-In Geometries</a>

- <a href='https://stevinz.github.io/three-subdivide/MorphTargets.html'>Morph Target Animation</a>

## Screenshot

<p align="center"><img width='400' src='example/textures/subdivded.jpg' alt='Loop Subdivision Demo' /></p>

## Background

&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;At one point, [three.js](https://threejs.org/) included a subdivision surface modifier in the extended examples, it was removed in r125. This modifier was originally based on the [Catmull-Clark](https://en.wikipedia.org/wiki/Catmull%E2%80%93Clark_subdivision_surface) algorithm, which works best for geometry with convex coplanar n-gon faces. In three.js r60 the modifier was changed to use the Loop algorithm, which was designed to work better with triangle based meshes.

&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;The Loop algorithm, however, doesn't always provide uniform results as the vertices are skewed toward the most used vertex positions. A triangle box (like `BoxGeometry` for example) will favor some corners more than others. To alleviate this issue, this implementation includes an initial pass to split coplanar faces at their shared edges. It starts by splitting along the longest shared edge first, and then from that midpoint it splits to any remaining coplanar shared edges. This can be disabled by passing 'split' as false.
</div>

&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;Also by default, this implementation inserts new UV coordinates, but does not average them using the Loop algorithm. In some cases (often in flat geometries) this will produce undesired results, a noticeable tearing will occur. In such cases, try passing 'uvSmooth' as true to enable UV averaging.

## Install

- Option 1: Copy file `LoopSubdivision.js`, import from file...

```javascript
import { LoopSubdivision } from 'LoopSubdivision.js';
```

- Option 2: Install from [npm](https://www.npmjs.com/package/three-subdivide), import from 'three-subdivide'...
```
npm install three-subdivide
```
```javascript
import { LoopSubdivision } from 'three-subdivide';
```

- Option 3: Import directly from CDN...
```javascript
import { LoopSubdivision } from 'https://unpkg.com/three-subdivide/build/index.module.js';
```

## Usage

To create subdivided geometry, use the static function `modify()`. The following code creates a cube with smoothed geometry and adds it to a three.js `Scene`.

```javascript
import * as THREE from 'three';
import { LoopSubdivision } from 'LoopSubdivision.js';

const iterations = 1;

const params = {
    split:          true,       // optional, default: true
    uvSmooth:       false,      // optional, default: false
    preserveEdges:  false,      // optional, default: false
    flatOnly:       false,      // optional, default: false
    maxTriangles:   Infinity,   // optional, default: Infinity
    topologyAware:  false,      // optional, default: false
};

const geometry = LoopSubdivision.modify(new THREE.BoxGeometry(), iterations, params);

const material = new THREE.MeshNormalMaterial();
const mesh = new THREE.Mesh(geometry, material);

const scene = new THREE.Scene();
scene.add(mesh);
```

## Modify

LoopSubdivision.modify(bufferGeometry, iterations = 1, params = {}) {

- [bufferGeometry]() : BufferGeometry - existing three.js BufferGeometry object to be subdivided
- [iterations]() : Int (optional) - total passes of subdivision to apply, generally between 1 to 5
- [params]() : Object (optional) - optional parameters object, see below

Parameters Object ('params')

- [split]() : Boolean (optional) - split coplanar faces at their shared edges before subdividing?
- [uvSmooth]() : Boolean (optional) - smooth UV coordinates during subdivision?
- [preserveEdges]() Boolean (optional) - should edges / breaks in geometry be ignored during subdivision?
- [flatOnly]() : Boolean (optioanl) - subdivide triangles but do not apply smoothing?
- [maxTriangles]() : Number (optional) - limits subdivision to meshes with less than this number of triangles
- [topologyAware]() : Boolean (optional, default: false) - preserve the true control cage topology through `geometry.userData.loopVertexIds` instead of matching vertices by hashed position

> NOTE: This modifier converts geometry to non-indexed before the subdivision algorithm is applied. If desired, you can use [BufferGeometryUtils.mergeVertices](https://threejs.org/docs/?q=buffer#examples/en/utils/BufferGeometryUtils.mergeVertices) to re-index geometry.

## Topology Aware Subdivision

The default behavior finds neighbors and edge opposites through hashed vertex positions. On an editable control cage that is ambiguous: UV seams duplicate one control point into several buffer entries, and two disconnected components can occupy the same coordinates. A midpoint landing exactly on an existing vertex then gets merged into the wrong branch.

Pass `topologyAware: true` to drive every connectivity decision from explicit control point identities instead of positions.

### Control point identities

`geometry.userData.loopVertexIds` is an array of non-negative safe integers with one entry per position element (per triangle corner of the non-indexed geometry).

- Corners split by a UV seam may carry the **same** identity, so they stay one geometric control point while keeping their own UVs.
- Coincident corners of independent, disconnected components carry **different** identities and never connect.
- Corners sharing an identity must have identical positions and identical position morph values.
- Indexed geometry without `loopVertexIds` uses the original vertex indices as identities. Non-indexed geometry must provide the array explicitly.
- Malformed arrays (wrong length, negative or non-integer ids, inconsistent positions / morph values) throw before any result geometry is produced.

The result stays non-indexed, keeps the same attribute names, and carries its own `userData.loopVertexIds`. New edge points receive deterministic identities above every existing identity; points produced by the same geometric edge share one identity, while an edge point and a coincident old point keep separate identities. Identities travel through the coplanar presplit, `flat`, `smooth` and every later iteration.

### Rules

- Interior old points use Loop's beta weights (with the `weight` blend); interior edge points use 3/8 endpoint + 1/8 each opposite corner.
- Boundary old points use 3/4 own + 1/8 for each boundary neighbor; boundary edge points are midpoints. `preserveEdges: true` fixes boundary old points in place.
- `flatOnly: true` only refines the mesh; old points do not move.
- UVs keep the face-linear interpolation of `uvSmooth: false`. No UV smoothing chart is added, so `topologyAware: true` together with `uvSmooth: true` is rejected.
- Position morph targets (absolute or relative) reuse the exact base-cage geometric weights; adjacency is never recomputed from morphed coordinates.
- The coplanar presplit still follows its existing edge selection rules, but only coordinates edges genuinely shared through identity, so touching components are not treated as adjacent. Material groups follow the actual sub faces.
- Subdividing a result again is equivalent to requesting both rounds in one call (positions, per-corner attributes and identities; identity numbering may differ only by a consistent rename).

### JavaScript example

```javascript
import * as THREE from 'three';
import { LoopSubdivision } from './src/index.js';

// Non-indexed cage: the shared edge's corners are duplicated for a UV seam and
// reference the same identities; the second component sits on the same coordinates
// but uses a disjoint identity range.
const geometry = new THREE.BufferGeometry();
geometry.setAttribute('position', new THREE.Float32BufferAttribute([
    0, 0, 0,  1, 0, 0,  0, 1, 0,   // component A, face 0
    0, 0, 0,  0, 1, 0, -1, 1, 0,   // component A, face 1 (UV seam)
    0, 0, 0,  0, -1, 0, 1, -1, 0,  // component B, coincident but disconnected
], 3));
geometry.setAttribute('uv', new THREE.Float32BufferAttribute([
    0, 0, 1, 0, 0, 1,
    5, 5, 5, 6, 4, 6,
    2, 2, 3, 2, 2, 3,
], 2));
geometry.userData.loopVertexIds = [
    0, 1, 2,
    0, 2, 3,
    10, 11, 12,
];

const result = LoopSubdivision.modify(geometry, 2, { topologyAware: true });

// The direct entry points accept the same option.
const oneFlat = LoopSubdivision.flat(geometry, { topologyAware: true });
const oneSmooth = LoopSubdivision.smooth(geometry, { topologyAware: true });
const presplit = LoopSubdivision.edgeSplit(geometry, { topologyAware: true });

// Result identities: old points keep their ids, edge points get fresh deterministic ids.
console.log(result.userData.loopVertexIds);
```

A runnable version that writes the input and two-round result to JSON is available at `examples/topology.mjs`:

```bash
node examples/topology.mjs output.json
```

