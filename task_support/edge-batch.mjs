// Targeted edge-case checks for MeshBVH.raycastFirstBatch. Verification helper:
//   node --import ./task_support/loader.mjs task_support/edge-batch.mjs
import assert from 'node:assert/strict';
import { MeshBVH } from '../src/core/MeshBVH.js';
import {
	BufferGeometry, Float32BufferAttribute, Ray, Vector3,
	FrontSide, DoubleSide, MeshBasicMaterial,
} from 'three';

// Two coplanar quads at z = 0 in separate groups (two roots in direct mode).
// Quad 0 spans x in [0, 1], quad 1 spans x in [0.5, 1.5], so rays through the
// overlap x in [0.5, 1] hit equidistant triangles in both roots.
function makeTwoQuads() {

	const geometry = new BufferGeometry();
	geometry.setAttribute( 'position', new Float32BufferAttribute( [
		// quad 0 (group 0)
		0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0,
		// quad 1 (group 1)
		0.5, 0, 0, 1.5, 0, 0, 0.5, 1, 0, 1.5, 1, 0,
	], 3 ) );
	geometry.setAttribute( 'uv', new Float32BufferAttribute( [
		0, 0, 1, 0, 0, 1, 1, 1,
		0, 0, 1, 0, 0, 1, 1, 1,
	], 2 ) );
	geometry.setIndex( [ 0, 1, 2, 1, 3, 2, 4, 5, 6, 5, 7, 8 ] );
	geometry.computeVertexNormals();
	geometry.addGroup( 0, 6, 0 );
	geometry.addGroup( 6, 6, 1 );
	return geometry;

}

const materials = [
	new MeshBasicMaterial( { side: FrontSide } ),
	new MeshBasicMaterial( { side: DoubleSide } ),
];

for ( const indirect of [ false, true ] ) {

	const bvh = new MeshBVH( makeTwoQuads(), { indirect, maxLeafSize: 1 } );
	const mode = indirect ? 'indirect' : 'direct';

	// 1. exact tie: ray straight down onto the shared diagonal edge (x + y = 1) of
	// quad 0's two triangles - both triangles are equidistant
	const tieRay = new Ray( new Vector3( 0.25, 0.75, 1 ), new Vector3( 0, 0, -1 ) );
	const tieBatch = bvh.raycastFirstBatch( [ { ray: tieRay, near: 0, far: Infinity } ], materials );
	const tieSingle = bvh.raycastFirst( tieRay, materials, 0, Infinity );
	assert.ok( tieBatch[ 0 ] && tieSingle, `${ mode }: tie ray should hit` );
	assert.equal( tieBatch[ 0 ].distance, tieSingle.distance, `${ mode }: tie distance must match exactly` );

	// 2. near > far behaves like the single-ray entry (no hit)
	const weird = new Ray( new Vector3( 0.5, 0.5, 1 ), new Vector3( 0, 0, -1 ) );
	const weirdBatch = bvh.raycastFirstBatch( [ { ray: weird, near: 2, far: 1 } ], materials );
	const weirdSingle = bvh.raycastFirst( weird, materials, 2, 1 );
	assert.equal( weirdBatch[ 0 ], weirdSingle, `${ mode }: near > far` );

	// 3. duplicate rays in multiple slots stay independent
	const dup = new Ray( new Vector3( 0.25, 0.25, 2 ), new Vector3( 0, 0, -1 ) );
	const dupBatch = bvh.raycastFirstBatch( [
		{ ray: dup, near: 0, far: Infinity },
		{ ray: dup, near: 0, far: 1.5 }, // clipped before the surface -> null
		{ ray: dup },                    // defaults
	], materials );
	assert.equal( dupBatch[ 0 ].distance, 2, `${ mode }: dup slot 0` );
	assert.equal( dupBatch[ 1 ], null, `${ mode }: dup slot 1 clipped by own far` );
	assert.equal( dupBatch[ 2 ].distance, 2, `${ mode }: dup slot 2 defaults` );

	// 4. cross-root exact tie: ray through the coplanar overlap hits equidistant
	// triangles in both roots - both entries must report the same distance and the
	// same (first root's) triangle
	const crossRay = new Ray( new Vector3( 0.75, 0.5, 1 ), new Vector3( 0, 0, -1 ) );
	const crossBatch = bvh.raycastFirstBatch( [ { ray: crossRay, near: 0, far: Infinity } ], materials );
	const crossSingle = bvh.raycastFirst( crossRay, materials, 0, Infinity );
	assert.ok( crossBatch[ 0 ] && crossSingle, `${ mode }: overlap ray should hit` );
	assert.equal( crossBatch[ 0 ].distance, 1, `${ mode }: overlap distance` );
	assert.equal( crossBatch[ 0 ].distance, crossSingle.distance, `${ mode }: cross-root tie distance` );
	assert.equal( crossBatch[ 0 ].faceIndex, crossSingle.faceIndex, `${ mode }: cross-root tie keeps first root` );

	// 5. input slots and rays are not mutated by the call
	const ray = new Ray( new Vector3( 0.25, 0.25, 2 ), new Vector3( 0, 0, -1 ) );
	const slot = { ray, near: 0, far: 10 };
	bvh.raycastFirstBatch( [ slot ], materials );
	assert.equal( slot.far, 10, `${ mode }: slot far must not be mutated` );
	assert.equal( ray.origin.z, 2, `${ mode }: ray must not be mutated` );

	console.log( `${ mode }: edge cases OK (roots=${ bvh._roots.length })` );

}

console.log( 'EDGE CASES OK' );
