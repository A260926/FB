import fs from 'node:fs';
import { pathToFileURL } from 'node:url';
import { LODView } from '../src/renderers/common/LODView.js';
import { fixture } from '../task_support/fixture.mjs';
import { collect } from '../task_support/collect.mjs';
import { Mesh } from '../src/objects/Mesh.js';
import { PlaneGeometry } from '../src/geometries/PlaneGeometry.js';
import { MeshBasicMaterial } from '../src/materials/MeshBasicMaterial.js';

/**
 * Demonstrates two independent screen-space-error LOD views.
 *
 * The fixture provides high/low plane resources, a reference sphere of radius
 * 1, level 1 error 0.2, fov 90, height 100, pixel error 1 and hysteresis 0.1.
 * Camera A starts at z 9 and camera B at z 13. Both then move to z 11.5.
 * Each camera keeps its own history across the move, so A retains the high
 * level and B retains the low level.
 *
 * @param {string} outputPath - JSON output path.
 */
export function run( outputPath ) {

	const { scene, lod, high, low, a, b } = fixture();

	lod.screenSpaceError = true;
	lod.setLevelError( 0, 0 ).setLevelError( 1, 0.2 );

	const viewA = new LODView( a, { pixelError: 1, hysteresis: 0.1 } );
	const viewB = new LODView( b, { pixelError: 1, hysteresis: 0.1 } );

	// Establish the two independent histories at z 9 and z 13.

	viewA.begin( scene, 100 );
	viewB.begin( scene, 100 );

	// Move both cameras to z 11.5 and capture a frame per view.

	a.position.z = 11.5;
	b.position.z = 11.5;

	const frameA = viewA.begin( scene, 100 );
	const frameB = viewB.begin( scene, 100 );

	const views = [
		collectResources( scene, a, frameA ),
		collectResources( scene, b, frameB )
	];

	// B's low level becomes unavailable: the ideal level is retained but the
	// collection falls back to the ready finer level.

	lod.setLevelReady( 1, false );
	const fallbackFrame = viewB.begin( scene, 100 );
	const fallback = collectResources( scene, b, fallbackFrame );

	// The low level becomes ready again.

	lod.setLevelReady( 1, true );
	const oldFrame = viewB.begin( scene, 100 );

	// Replace level 1 with a detached equivalent mesh that carries the same
	// error/readiness metadata.

	const replacement = new Mesh( new PlaneGeometry( 1, 1 ), new MeshBasicMaterial() );
	replacement.name = 'replacement';
	lod.replaceLevel( 1, replacement, { error: 0.2, ready: true } );

	const nextFrame = viewB.begin( scene, 100 );

	const result = {
		views,
		fallback,
		oldFrame: collectResources( scene, b, oldFrame ),
		nextFrame: collectResources( scene, b, nextFrame )
	};

	fs.writeFileSync( outputPath, JSON.stringify( result, null, 2 ) );

	// Sanity-check the documented example expectations from actual render
	// items before reporting success.

	const expected = {
		views: [ [ 'high' ], [ 'low' ] ],
		fallback: [ 'high' ],
		oldFrame: [ 'low' ],
		nextFrame: [ 'replacement' ]
	};

	if ( JSON.stringify( result ) !== JSON.stringify( expected ) ) {

		throw new Error( 'examples/lod-views.mjs: unexpected collection result ' + JSON.stringify( result ) );

	}

	// `high`/`low` were never mutated by the views.

	if ( high.visible !== true || low.visible !== true ) {

		throw new Error( 'examples/lod-views.mjs: authored visibility was modified' );

	}

	console.log( 'EXAMPLE_RESOURCES ' + JSON.stringify( result ) );

}

function collectResources( scene, camera, frame ) {

	return collect( scene, camera, frame ).items.map( ( item ) => item.object.name );

}

if ( import.meta.url === pathToFileURL( process.argv[ 1 ] ).href ) {

	const outputPath = process.argv[ 2 ];

	if ( ! outputPath ) {

		throw new Error( 'examples/lod-views.mjs: an output JSON path argument is required' );

	}

	run( outputPath );

}
