// Randomized differential test: MeshBVH.raycastFirstBatch vs MeshBVH.raycastFirst.
// Verification helper - run with:
//   node --import ./task_support/loader.mjs task_support/fuzz-batch.mjs
import { MeshBVH } from '../src/core/MeshBVH.js';
import {
	BufferGeometry, Float32BufferAttribute, Ray, Vector3,
	FrontSide, BackSide, DoubleSide, MeshBasicMaterial,
} from 'three';

let _seed = 987654321;
function rand() {

	_seed = ( _seed * 1664525 + 1013904223 ) >>> 0;
	return _seed / 2 ** 32;

}

function makeGeometry( n, groupCount ) {

	const positions = [];
	const uvs = [];
	for ( let iy = 0; iy <= n; iy ++ ) {

		for ( let ix = 0; ix <= n; ix ++ ) {

			const x = ix / n * 4 - 2;
			const y = iy / n * 4 - 2;
			// flatten some vertices so shared-edge / coplanar ties occur
			const q = rand() < 0.3 ? 0 : 1;
			const z = q * ( 0.3 * Math.sin( x * 2.1 ) * Math.cos( y * 1.7 ) ) + ( rand() - 0.5 ) * 0.02;
			positions.push( x, y, z );
			uvs.push( ix / n, iy / n );

		}

	}

	const row = n + 1;
	const buckets = Array.from( { length: groupCount }, () => [] );
	for ( let iy = 0; iy < n; iy ++ ) {

		for ( let ix = 0; ix < n; ix ++ ) {

			const a = iy * row + ix;
			const b = a + 1;
			const c = a + row;
			const d = c + 1;
			const g = Math.min( groupCount - 1, Math.floor( ix / n * groupCount ) );
			buckets[ g ].push( a, b, c, b, d, c );

		}

	}

	const geometry = new BufferGeometry();
	geometry.setAttribute( 'position', new Float32BufferAttribute( positions, 3 ) );
	geometry.setAttribute( 'uv', new Float32BufferAttribute( uvs, 2 ) );
	const index = [];
	let start = 0;
	for ( let g = 0; g < groupCount; g ++ ) {

		index.push( ...buckets[ g ] );
		geometry.addGroup( start, buckets[ g ].length, g );
		start += buckets[ g ].length;

	}

	geometry.setIndex( index );
	geometry.computeVertexNormals();
	return geometry;

}

function randomRay() {

	const o = new Vector3( ( rand() - 0.5 ) * 6, ( rand() - 0.5 ) * 6, ( rand() - 0.5 ) * 6 );
	let d;
	if ( rand() < 0.7 ) {

		// aim at a random point on the terrain so most rays hit something
		d = new Vector3( ( rand() - 0.5 ) * 4, ( rand() - 0.5 ) * 4, ( rand() - 0.5 ) * 0.6 ).sub( o );

	} else {

		d = new Vector3( rand() - 0.5, rand() - 0.5, rand() - 0.5 );

	}

	if ( rand() < 0.25 ) d.x = 0;
	if ( rand() < 0.25 ) d.y = 0;
	if ( rand() < 0.25 ) d.z = 0;
	if ( d.lengthSq() === 0 ) d.z = 1;
	d.normalize();
	return new Ray( o, d );

}

const SIDE_NAMES = { 0: 'Front', 1: 'Back', 2: 'Double' };
let failures = 0;
let tieDiffs = 0;
let totalSlots = 0;
let totalHits = 0;

for ( let iter = 0; iter < 1000; iter ++ ) {

	const groupCount = 1 + Math.floor( rand() * 3 );
	const geometry = makeGeometry( 4 + Math.floor( rand() * 8 ) * 2, groupCount );
	const sides = [ FrontSide, BackSide, DoubleSide ];
	const materials = Array.from( { length: groupCount }, () => new MeshBasicMaterial( { side: sides[ Math.floor( rand() * 3 ) ] } ) );
	const materialOrSide = groupCount === 1 ? materials[ 0 ] : materials;
	const indirect = rand() < 0.5;
	const maxLeafSize = [ 1, 3, 10 ][ Math.floor( rand() * 3 ) ];
	const bvh = new MeshBVH( geometry, { indirect, maxLeafSize } );

	const slotCount = 1 + Math.floor( rand() * 32 );
	const batch = [];
	for ( let i = 0; i < slotCount; i ++ ) {

		if ( rand() < 0.25 ) {

			batch.push( null );
			continue;

		}

		const slot = { ray: randomRay() };
		if ( rand() < 0.7 ) slot.near = rand() < 0.2 ? rand() * 5 : 0;
		if ( rand() < 0.7 ) slot.far = rand() < 0.3 ? rand() * 4 : Infinity;
		batch.push( slot );

	}

	const batched = bvh.raycastFirstBatch( batch, materialOrSide );
	if ( batched.length !== slotCount ) {

		console.log( `FAIL iter ${ iter }: result length ${ batched.length } != ${ slotCount }` );
		failures ++;
		continue;

	}

	for ( let i = 0; i < slotCount; i ++ ) {

		const slot = batch[ i ];
		const single = slot == null ? null : bvh.raycastFirst(
			slot.ray, materialOrSide,
			slot.near === undefined ? 0 : slot.near,
			slot.far === undefined ? Infinity : slot.far,
		);
		const got = batched[ i ];
		totalSlots ++;

		if ( single === null || got === null ) {

			if ( single !== got ) {

				console.log( `FAIL iter ${ iter } slot ${ i }: batch=${ got && got.distance } single=${ single && single.distance }` +
					` (groups=${ groupCount } sides=${ materials.map( m => SIDE_NAMES[ m.side ] ) } indirect=${ indirect } leaf=${ maxLeafSize })` );
				failures ++;

			}

			continue;

		}

		totalHits ++;
		const dd = Math.abs( got.distance - single.distance );
		const scale = Math.max( 1, Math.abs( single.distance ) );
		if ( dd / scale > 1e-6 ) {

			console.log( `FAIL iter ${ iter } slot ${ i }: distance batch=${ got.distance } single=${ single.distance }` );
			failures ++;

		} else if ( got.faceIndex !== single.faceIndex || got.face.materialIndex !== single.face.materialIndex ) {

			tieDiffs ++;
			console.log( `TIE-DIFF iter ${ iter } slot ${ i }: d=${ got.distance } face ${ got.faceIndex }/${ single.faceIndex }` +
				` mat ${ got.face.materialIndex }/${ single.face.materialIndex }` );

		}

		// interpolated data must belong to the slot's own hit triangle
		if ( got.uv && single.uv && got.faceIndex === single.faceIndex ) {

			if ( Math.abs( got.uv.x - single.uv.x ) > 1e-5 || Math.abs( got.uv.y - single.uv.y ) > 1e-5 ) {

				console.log( `FAIL iter ${ iter } slot ${ i }: uv mismatch` );
				failures ++;

			}

		}

	}

}

console.log( `done: ${ totalSlots } slots (${ totalHits } hits), ${ failures } failures, ${ tieDiffs } equal-distance face diffs` );
process.exitCode = failures === 0 ? 0 : 1;
