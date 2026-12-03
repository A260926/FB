// Node example for MeshBVH.raycastFirstBatch: nearest-hit queries for a batch of
// up to 32 rays in a single BVH traversal, with per-ray near/far clips.
//
// A heightfield mesh with two material groups (FrontSide / DoubleSide) is queried
// with (A) a batch of coherent rays, as emitted when baking probes, and (B) a batch
// containing empty slots, reversed rays, and short far clips. Every slot is compared
// against the single-ray MeshBVH.raycastFirst entry point, and the number of BVH
// node bounds reads is printed for the batched traversal and for dispatching the
// rays one by one. Both direct (multi-root) and indirect BVH modes are exercised.
//
// Run from the repo root:
//   node --import ./task_support/loader.mjs task_support/batch-raycast-demo.mjs

import { MeshBVH } from '../src/core/MeshBVH.js';
import { nodeReadCounter } from '../src/core/utils/intersectUtils.js';
import {
	BufferGeometry, Float32BufferAttribute, Ray, Vector3,
	FrontSide, DoubleSide, MeshBasicMaterial,
} from 'three';

// deterministic rng so the example output is stable
let _seed = 0x2f6e2b1;
function rand() {

	_seed = ( _seed * 1664525 + 1013904223 ) >>> 0;
	return _seed / 2 ** 32;

}

// A heightfield over [-2, 2]^2 facing +z. Quads with ix < n / 2 are emitted first so
// the two material groups occupy contiguous index ranges (which also gives the
// direct-mode BVH two roots).
function buildTerrain( n = 12 ) {

	const positions = [];
	const uvs = [];
	for ( let iy = 0; iy <= n; iy ++ ) {

		for ( let ix = 0; ix <= n; ix ++ ) {

			const x = ix / n * 4 - 2;
			const y = iy / n * 4 - 2;
			const z = 0.35 * Math.sin( x * 2.1 ) * Math.cos( y * 1.7 ) + 0.06 * Math.sin( x * 5.3 + y * 3.1 );
			positions.push( x, y, z );
			uvs.push( ix / n, iy / n );

		}

	}

	const row = n + 1;
	const group0 = [];
	const group1 = [];
	for ( let iy = 0; iy < n; iy ++ ) {

		for ( let ix = 0; ix < n; ix ++ ) {

			const a = iy * row + ix;
			const b = a + 1;
			const c = a + row;
			const d = c + 1;
			( ix < n / 2 ? group0 : group1 ).push( a, b, c, b, d, c );

		}

	}

	const geometry = new BufferGeometry();
	geometry.setAttribute( 'position', new Float32BufferAttribute( positions, 3 ) );
	geometry.setAttribute( 'uv', new Float32BufferAttribute( uvs, 2 ) );
	geometry.setIndex( [ ...group0, ...group1 ] );
	geometry.computeVertexNormals();
	geometry.addGroup( 0, group0.length, 0 );
	geometry.addGroup( group0.length, group1.length, 1 );
	return geometry;

}

// per-group materials: front side only on the -x half, double sided on the +x half
const materials = [
	new MeshBasicMaterial( { side: FrontSide } ),
	new MeshBasicMaterial( { side: DoubleSide } ),
];

// batch A: 32 coherent rays from above, roughly straight down, like a probe bake
function makeCoherentBatch() {

	const batch = [];
	for ( let i = 0; i < 32; i ++ ) {

		const px = - 1.6 + ( i % 8 ) * 0.32 + ( rand() - 0.5 ) * 0.06;
		const py = - 1.4 + Math.floor( i / 8 ) * 0.62 + ( rand() - 0.5 ) * 0.06;
		const direction = new Vector3( ( rand() - 0.5 ) * 0.1, ( rand() - 0.5 ) * 0.1, - 1 ).normalize();
		batch.push( { ray: new Ray( new Vector3( px, py, 2.5 ), direction ), near: 0, far: Infinity } );

	}

	return batch;

}

// batch B: empty slots, reversed rays, short far clips, near past the surface,
// a ray pointing away, and slots relying on the default near/far
function makeMixedBatch() {

	const down = ( x, y ) => new Ray( new Vector3( x, y, 2.5 ), new Vector3( 0, 0, - 1 ) );
	const up = ( x, y ) => new Ray( new Vector3( x, y, - 2.5 ), new Vector3( 0, 0, 1 ) );

	const batch = new Array( 12 ).fill( null );
	batch[ 0 ] = { ray: down( 0.9, 0.4 ), near: 0, far: Infinity };          // hits group 1 front
	// slot 1: empty
	batch[ 2 ] = { ray: up( 0.9, 0.4 ), near: 0, far: Infinity };            // reversed: hits group 1 back face (DoubleSide)
	batch[ 3 ] = { ray: up( - 0.9, 0.4 ), near: 0, far: Infinity };          // reversed: group 0 back face (FrontSide) -> miss
	batch[ 4 ] = { ray: down( 0.5, - 0.7 ), near: 0, far: 1.0 };             // short far -> miss
	batch[ 5 ] = { ray: down( 0.5, - 0.7 ), near: 10, far: Infinity };       // near past the surface -> miss
	// slot 6: empty
	batch[ 7 ] = { ray: new Ray( new Vector3( 0.5, - 0.7, 2.5 ), new Vector3( 0, 0, 1 ) ), near: 0, far: Infinity }; // away -> miss
	batch[ 8 ] = { ray: new Ray( new Vector3( - 1.2, - 1.0, 2.5 ), new Vector3( 0.05, 0.02, - 1 ).normalize() ) }; // default near/far
	batch[ 9 ] = { ray: new Ray( new Vector3( 1.3, 1.1, 2.5 ), new Vector3( - 0.04, 0.03, - 1 ).normalize() ), near: 0, far: 5 };
	// slot 10: empty
	batch[ 11 ] = { ray: down( - 0.3, 0.9 ), near: 0, far: 3.0 };            // far clip that still reaches the surface

	return batch;

}

function formatHit( hit ) {

	if ( hit === null ) {

		return 'null';

	}

	const uv = hit.uv ? ` uv=(${ hit.uv.x.toFixed( 4 ) },${ hit.uv.y.toFixed( 4 ) })` : '';
	return `d=${ hit.distance.toFixed( 6 ) } face=${ hit.faceIndex } mat=${ hit.face.materialIndex }${ uv }`;

}

// hits must agree on distance, triangle, material, and interpolated data
function hitsMatch( a, b ) {

	if ( a === null || b === null ) {

		return a === b;

	}

	if ( Math.abs( a.distance - b.distance ) > 1e-6 ) return false;
	if ( a.faceIndex !== b.faceIndex ) return false;
	if ( a.face.materialIndex !== b.face.materialIndex ) return false;
	if ( a.point.distanceTo( b.point ) > 1e-5 ) return false;
	if ( a.uv && b.uv && ( Math.abs( a.uv.x - b.uv.x ) > 1e-5 || Math.abs( a.uv.y - b.uv.y ) > 1e-5 ) ) return false;
	if ( a.normal && b.normal && a.normal.distanceTo( b.normal ) > 1e-5 ) return false;
	return true;

}

function countNodeReads( fn ) {

	nodeReadCounter.count = 0;
	nodeReadCounter.enabled = true;
	const result = fn();
	nodeReadCounter.enabled = false;
	return { result, reads: nodeReadCounter.count };

}

let mismatchCount = 0;
function runBatch( label, bvh, batch ) {

	const slotCount = batch.length;
	const activeCount = batch.filter( slot => slot != null ).length;

	// batched traversal: every node is read once per batch
	const batched = countNodeReads( () => bvh.raycastFirstBatch( batch, materials ) );

	// reference: dispatch each ray through the existing single-ray entry point
	const single = countNodeReads( () => batch.map( slot => {

		if ( slot == null ) {

			return null;

		}

		const { ray, near = 0, far = Infinity } = slot;
		return bvh.raycastFirst( ray, materials, near, far );

	} ) );

	console.log( `-- ${ label }: ${ activeCount } active of ${ slotCount} slots --` );
	for ( let i = 0; i < slotCount; i ++ ) {

		if ( batch[ i ] == null ) {

			const ok = batched.result[ i ] === null;
			if ( ! ok ) mismatchCount ++;
			console.log( `slot ${ String( i ).padStart( 2 ) }  (empty)  batch=null  single=null  ${ ok ? 'OK' : 'MISMATCH' }` );
			continue;

		}

		const ok = hitsMatch( batched.result[ i ], single.result[ i ] );
		if ( ! ok ) mismatchCount ++;
		console.log(
			`slot ${ String( i ).padStart( 2 ) }  batch: ${ formatHit( batched.result[ i ] ) }` +
			`  | single: ${ formatHit( single.result[ i ] ) }  ${ ok ? 'OK' : 'MISMATCH' }`
		);

	}

	const ratio = ( single.reads / batched.reads ).toFixed( 2 );
	console.log( `node reads — batch: ${ batched.reads } | ${ activeCount } single-ray dispatches: ${ single.reads } (${ ratio }x)` );
	console.log( '' );

}

const terrain = buildTerrain();
for ( const indirect of [ false, true ] ) {

	const bvh = new MeshBVH( terrain.clone(), { indirect } );
	const mode = indirect ? 'indirect' : 'direct';
	console.log( `=== ${ mode } mode (${ bvh._roots.length } roots) ===` );

	runBatch( 'batch A: coherent rays', bvh, makeCoherentBatch() );
	runBatch( 'batch B: empty slots, reversed rays, short far', bvh, makeMixedBatch() );

}

// input contract checks
const probeBvh = new MeshBVH( terrain.clone() );
const throwCases = [
	[ 'more than 32 slots', () => probeBvh.raycastFirstBatch( new Array( 33 ).fill( null ) ) ],
	[ 'slot without a ray', () => probeBvh.raycastFirstBatch( [ { near: 0 } ] ) ],
];
for ( const [ label, fn ] of throwCases ) {

	try {

		fn();
		console.log( `${ label }: no error thrown (MISMATCH)` );
		mismatchCount ++;

	} catch ( e ) {

		console.log( `${ label }: throws "${ e.message }"  OK` );

	}

}

const emptyResult = probeBvh.raycastFirstBatch( [ null, null ] );
const emptyOk = emptyResult.length === 2 && emptyResult.every( r => r === null );
if ( ! emptyOk ) mismatchCount ++;
console.log( `all-empty batch -> [${ emptyResult.map( r => String( r ) ).join( ', ' ) }]  ${ emptyOk ? 'OK' : 'MISMATCH' }` );

console.log( '' );
if ( mismatchCount === 0 ) {

	console.log( 'ALL SLOTS MATCH raycastFirst' );

} else {

	console.log( `${ mismatchCount } MISMATCHES FOUND` );
	process.exitCode = 1;

}
