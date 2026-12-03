import { COUNT, OFFSET, LEFT_NODE, RIGHT_NODE, IS_LEAF, SPLIT_AXIS } from '../utils/nodeBufferUtils.js';
import { BufferStack } from '../utils/BufferStack.js';
import { nodeReadCounter } from '../utils/intersectUtils.js';
import { intersectClosestTri } from '../utils/iterationUtils.generated.js';
import { intersectClosestTri_indirect } from '../utils/iterationUtils_indirect.generated.js';

const _xyzFields = [ 'x', 'y', 'z' ];

// Traverses the BVH once for a whole batch of up to 32 rays, advancing every ray
// that may still pass through a node in the same node visit so the bounds of each
// touched node are only read once per batch rather than once per ray. The "state"
// object is prepared by MeshBVH.raycastFirstBatch and is mutated in place:
//
// state = {
// 	mask,         // bitmask of the active slots - bit i corresponds to batch slot i
// 	rays,         // Array of Ray per slot
// 	nears, fars,  // Float64Array of per-slot clip distances - "fars" is tightened on hits
// 	ox, oy, oz,   // Float64Array of per-slot ray origins
// 	ix, iy, iz,   // Float64Array of per-slot inverse ray directions
// 	results,      // Array of Intersection|null per slot
// }
export function raycastFirstBatch/* @echo INDIRECT_STRING */( bvh, root, materialOrSide, state ) {

	BufferStack.setBuffer( bvh._roots[ root ] );

	// find the subset of rays that can pass through the root bounds and traverse
	const rootMask = intersectsNodeBoundsMask( 0, BufferStack.float32Array, state, state.mask );
	if ( rootMask !== 0 ) {

		_raycastFirstBatch( 0, bvh, materialOrSide, state, rootMask );

	}

	BufferStack.clearBuffer();

}

function _raycastFirstBatch( nodeIndex32, bvh, materialOrSide, state, mask ) {

	const { float32Array, uint16Array, uint32Array } = BufferStack;
	const nodeIndex16 = nodeIndex32 * 2;

	const isLeaf = IS_LEAF( nodeIndex16, uint16Array );
	if ( isLeaf ) {

		const offset = OFFSET( nodeIndex32, uint32Array );
		const count = COUNT( nodeIndex16, uint16Array );
		const { rays, nears, fars, results } = state;

		let bits = mask;
		while ( bits !== 0 ) {

			const bit = bits & - bits;
			bits ^= bit;
			const i = 31 - Math.clz32( bit );

			let hit;
			/* @if INDIRECT */

			hit = intersectClosestTri_indirect( bvh, materialOrSide, rays[ i ], offset, count, nears[ i ], fars[ i ] );

			/* @else */

			hit = intersectClosestTri( bvh, materialOrSide, rays[ i ], offset, count, nears[ i ], fars[ i ] );

			/* @endif */

			const best = results[ i ];
			if ( hit !== null && ( best === null || hit.distance < best.distance ) ) {

				// keep the slot's existing hit on ties and only ever tighten
				// the ray's own far clip distance
				results[ i ] = hit;
				fars[ i ] = hit.distance;

			}

		}

	} else {

		// Use the first active ray to decide the child visit order. Batched rays are
		// typically coherent so a front to back order benefits the whole batch. Note
		// that correctness does not depend on the order the children are visited in.
		const splitAxis = SPLIT_AXIS( nodeIndex32, uint32Array );
		const xyzAxis = _xyzFields[ splitAxis ];
		const firstIndex = 31 - Math.clz32( mask & - mask );
		const leftToRight = state.rays[ firstIndex ].direction[ xyzAxis ] >= 0;

		// c1 is the child to check first
		let c1, c2;
		if ( leftToRight ) {

			c1 = LEFT_NODE( nodeIndex32 );
			c2 = RIGHT_NODE( nodeIndex32, uint32Array );

		} else {

			c1 = RIGHT_NODE( nodeIndex32, uint32Array );
			c2 = LEFT_NODE( nodeIndex32 );

		}

		// visit the near child first so per-ray far distances are tightened as early
		// as possible before the far child is tested
		const c1Mask = intersectsNodeBoundsMask( c1, float32Array, state, mask );
		if ( c1Mask !== 0 ) {

			_raycastFirstBatch( c1, bvh, materialOrSide, state, c1Mask );

		}

		const c2Mask = intersectsNodeBoundsMask( c2, float32Array, state, mask );
		if ( c2Mask !== 0 ) {

			_raycastFirstBatch( c2, bvh, materialOrSide, state, c2Mask );

		}

	}

}

// Tests every ray in "mask" against the given node's bounds and returns the bitmask
// of rays that pass. The node bounds are read from the buffer exactly once no matter
// how many rays are tested, which is where the batch saves node reads compared to
// issuing one raycastFirst call per ray. This mirrors "intersectsNodeBounds" exactly,
// including NaN handling, so batched rays are culled identically to single-ray queries.
function intersectsNodeBoundsMask( nodeIndex32, array, state, mask ) {

	if ( nodeReadCounter.enabled ) {

		nodeReadCounter.count ++;

	}

	const minx = array[ nodeIndex32 + 0 ];
	const miny = array[ nodeIndex32 + 1 ];
	const minz = array[ nodeIndex32 + 2 ];
	const maxx = array[ nodeIndex32 + 3 ];
	const maxy = array[ nodeIndex32 + 4 ];
	const maxz = array[ nodeIndex32 + 5 ];

	const { nears, fars, ox, oy, oz, ix, iy, iz } = state;

	let result = 0;
	let bits = mask;
	while ( bits !== 0 ) {

		const bit = bits & - bits;
		bits ^= bit;
		const i = 31 - Math.clz32( bit );

		const invdirx = ix[ i ],
			invdiry = iy[ i ],
			invdirz = iz[ i ];

		const originx = ox[ i ];
		const originy = oy[ i ];
		const originz = oz[ i ];

		let tmin, tmax, tymin, tymax, tzmin, tzmax;

		if ( invdirx >= 0 ) {

			tmin = ( minx - originx ) * invdirx;
			tmax = ( maxx - originx ) * invdirx;

		} else {

			tmin = ( maxx - originx ) * invdirx;
			tmax = ( minx - originx ) * invdirx;

		}

		if ( invdiry >= 0 ) {

			tymin = ( miny - originy ) * invdiry;
			tymax = ( maxy - originy ) * invdiry;

		} else {

			tymin = ( maxy - originy ) * invdiry;
			tymax = ( miny - originy ) * invdiry;

		}

		if ( ( tmin > tymax ) || ( tymin > tmax ) ) continue;

		if ( tymin > tmin || isNaN( tmin ) ) tmin = tymin;

		if ( tymax < tmax || isNaN( tmax ) ) tmax = tymax;

		if ( invdirz >= 0 ) {

			tzmin = ( minz - originz ) * invdirz;
			tzmax = ( maxz - originz ) * invdirz;

		} else {

			tzmin = ( maxz - originz ) * invdirz;
			tzmax = ( minz - originz ) * invdirz;

		}

		if ( ( tmin > tzmax ) || ( tzmin > tmax ) ) continue;

		if ( tzmin > tmin || tmin !== tmin ) tmin = tzmin;

		if ( tzmax < tmax || tmax !== tmax ) tmax = tzmax;

		if ( tmin <= fars[ i ] && tmax >= nears[ i ] ) {

			result |= bit;

		}

	}

	return result;

}
