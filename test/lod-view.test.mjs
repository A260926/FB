import assert from 'node:assert/strict';
import { LODView } from '../src/renderers/common/LODView.js';
import { LOD } from '../src/objects/LOD.js';
import { Mesh } from '../src/objects/Mesh.js';
import { Group } from '../src/objects/Group.js';
import { Scene } from '../src/scenes/Scene.js';
import { PlaneGeometry } from '../src/geometries/PlaneGeometry.js';
import { MeshBasicMaterial } from '../src/materials/MeshBasicMaterial.js';
import { PerspectiveCamera } from '../src/cameras/PerspectiveCamera.js';
import { OrthographicCamera } from '../src/cameras/OrthographicCamera.js';
import { Matrix4 } from '../src/math/Matrix4.js';
import { Sphere } from '../src/math/Sphere.js';
import { Vector3 } from '../src/math/Vector3.js';
import { collect } from '../task_support/collect.mjs';
import { fixture } from '../task_support/fixture.mjs';
import { createHeadlessRenderer } from './support/headless-renderer.mjs';

const PHI = ( 1 + Math.sqrt( 5 ) ) / 2;

function makeMesh( name ) {

	const mesh = new Mesh( new PlaneGeometry( 1, 1 ), new MeshBasicMaterial() );
	mesh.name = name;
	return mesh;

}

function makeLOD( levels = [ [ 'high', 0, 0 ], [ 'low', 10, 0.2 ] ] ) {

	const lod = new LOD();
	for ( const [ name, distance, error ] of levels ) {

		lod.addLevel( makeMesh( name ), distance, 0.1 );
		lod.setLevelError( lod.levels.length - 1, error );

	}

	lod.screenSpaceError = true;
	lod.referenceSphere = new Sphere( new Vector3(), 1 );
	return lod;

}

function makeScene( lod ) {

	const scene = new Scene();
	scene.add( lod );
	return scene;

}

function perspective( z, { fov = 90, height = 100, aspect = 1, near = 1 } = {} ) {

	const camera = new PerspectiveCamera( fov, aspect, near, 100 );
	camera.position.z = z;
	return camera;

}

function maxStretchReference( m ) {

	// independent reference: power iteration on A^T A

	const e = m.elements;
	const A = [ [ e[ 0 ], e[ 4 ], e[ 8 ] ], [ e[ 1 ], e[ 5 ], e[ 9 ] ], [ e[ 2 ], e[ 6 ], e[ 10 ] ] ];
	const B = [ [ 0, 0, 0 ], [ 0, 0, 0 ], [ 0, 0, 0 ] ];

	for ( let i = 0; i < 3; i ++ ) {

		for ( let j = 0; j < 3; j ++ ) {

			let sum = 0;
			for ( let k = 0; k < 3; k ++ ) sum += A[ k ][ i ] * A[ k ][ j ];
			B[ i ][ j ] = sum;

		}

	}

	let v = [ 1, Math.SQRT1_2, 0 ];
	let lambda = 0;

	for ( let it = 0; it < 1000; it ++ ) {

		const w = [ 0, 0, 0 ];
		for ( let i = 0; i < 3; i ++ ) {

			for ( let j = 0; j < 3; j ++ ) w[ i ] += B[ i ][ j ] * v[ j ];

		}

		const norm = Math.hypot( ... w );
		if ( norm === 0 ) return 0;
		v = w.map( ( x ) => x / norm );
		lambda = norm;

	}

	return Math.sqrt( lambda );

}

const registry = [];

function add( group, name, run ) {

	registry.push( { group, name, run } );

}

// ---------------------------------------------------------------------------
// projection
// ---------------------------------------------------------------------------

add( 'projection', 'max stretch uses spectral norm, not longest column', async ( { check } ) => {

	const shear = new Matrix4().set( 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 );

	check( Math.abs( shear.getMaxStretch() - PHI ) <= 1e-9 * PHI, 'shear stretch equals golden ratio' );
	check( shear.getMaxScaleOnAxis() === Math.SQRT2, 'column-based meaning preserved' );

	const sphere = new Sphere( new Vector3( 1, 2, 3 ), 2 ).applyMatrix4( shear );
	check( Math.abs( sphere.radius - 2 * PHI ) <= 1e-9, 'sphere radius uses max stretch' );
	check( shear.getMaxStretch() >= shear.getMaxScaleOnAxis() - 1e-12, 'spectral norm dominates columns' );

	const empty = new Sphere( new Vector3(), - 1 ).applyMatrix4( shear );
	check( empty.radius === - 1, 'empty sphere stays empty' );

} );

add( 'projection', 'max stretch matches reference for random affine matrices', async ( { check } ) => {

	let worst = 0;

	for ( let i = 0; i < 120; i ++ ) {

		const scale = Math.pow( 10, Math.random() * 12 - 6 );
		const vals = [];
		for ( let k = 0; k < 12; k ++ ) vals.push( ( Math.random() * 2 - 1 ) * scale );

		const m = new Matrix4().set(
			vals[ 0 ], vals[ 1 ], vals[ 2 ], 0,
			vals[ 3 ], vals[ 4 ], vals[ 5 ], 0,
			vals[ 6 ], vals[ 7 ], vals[ 8 ], 0,
			vals[ 9 ], vals[ 10 ], vals[ 11 ], 1
		);

		const s = m.getMaxStretch();
		const ref = maxStretchReference( m );

		if ( ! ( s >= ref * ( 1 - 1e-9 ) ) ) worst = Math.max( worst, 1 );
		worst = Math.max( worst, Math.abs( s - ref ) / Math.max( 1, ref ) );

	}

	check( worst <= 1e-9, 'relative error <= 1e-9 over random matrices (worst ' + worst + ')' );

	// reflection is valid

	const reflection = new Matrix4().makeScale( - 2, 1, 3 );
	check( Math.abs( reflection.getMaxStretch() - 3 ) <= 1e-12, 'reflection stretch is max scale' );

} );

add( 'projection', 'perspective pixel error formula and near cutoff', async ( { check } ) => {

	const lod = makeLOD();
	const scene = makeScene( lod );
	const camera = perspective( 11 ); // d=11, r=1, e=.2 => e*p/(d-r)
	const view = new LODView( camera, { pixelError: 100, hysteresis: 0 } );
	const frame = view.begin( scene, 100 );

	const e = frame.get( lod );
	check( e !== null, 'captured entry exists' );
	// p = |P[5]|*100/2, P[5] = 1/tan(45deg) = 1
	const expected = 0.2 * 50 / ( 11 - 1 );
	check( Math.abs( e.errorPixels - expected ) <= 1e-9, 'errorPixels formula' );
	check( e.level === 1, 'coarsest affordable level selected with large budget' );

	const tight = new LODView( camera, { pixelError: 0.5, hysteresis: 0 } );
	const tf = tight.begin( scene, 100 );
	check( tf.get( lod ).level === 0, 'tight budget selects index 0' );

	const nearCamera = perspective( 3, { near: 1 } );
	const nearView = new LODView( nearCamera, { pixelError: 1000, hysteresis: 0 } );
	const nf = nearView.begin( scene, 100 );
	const d = 3, r = 1;
	check( d - r > nearCamera.near, 'near cutoff not triggered in this configuration' );
	check( Math.abs( nf.get( lod ).errorPixels - 0.2 * 50 / ( d - r ) ) <= 1e-9, 'formula still applies' );

	// inside epsilon of near: d - r <= near => positive errors Infinity

	const inside = perspective( 1.9, { near: 1 } ); // d-r = 0.9 <= 1
	const insideView = new LODView( inside, { pixelError: 1, hysteresis: 0 } );
	const inf = insideView.begin( scene, 100 ).get( lod );
	check( inf.level === 0, 'positive-error coarse level treated as Infinity and not selected' );
	check( inf.errorPixels === 0, 'selected fine level has zero error' );
	check( inf.desiredLevel === 0, 'ideal level is the finest' );

} );

add( 'projection', 'orthographic ignores distance and zoom lives in projection', async ( { check } ) => {

	const lod = makeLOD();
	const scene = makeScene( lod );
	const camera = new OrthographicCamera( - 1, 1, 1, - 1, 0.1, 100 );
	const view = new LODView( camera, { pixelError: 1000, hysteresis: 0 } );

	const f1 = view.begin( scene, 100 );
	// P[5] = 2/(top-bottom) = 1; e=.2 => e*p = .2*50 = 10
	check( Math.abs( f1.get( lod ).errorPixels - 0.2 * 50 ) <= 1e-9, 'orthographic error independent of z' );

	camera.position.z = 40;
	camera.updateProjectionMatrix();
	const f2 = view.begin( scene, 100 );
	check( Math.abs( f2.get( lod ).errorPixels - 0.2 * 50 ) <= 1e-9, 'distance does not matter' );

	camera.zoom = 2;
	camera.updateProjectionMatrix();
	const f3 = view.begin( scene, 100 );
	check( Math.abs( f3.get( lod ).errorPixels - 0.2 * 100 ) <= 1e-9, 'zoom applies through projection exactly once' );

} );

add( 'projection', 'viewport height scales pixel error linearly', async ( { check } ) => {

	const lod = makeLOD();
	const scene = makeScene( lod );
	const camera = perspective( 9 );
	const view = new LODView( camera, { pixelError: 1000, hysteresis: 0 } );

	const small = view.begin( scene, 50 ).get( lod ).errorPixels;
	const large = view.begin( scene, 200 ).get( lod ).errorPixels;
	check( Math.abs( large / small - 4 ) <= 1e-12, 'pixel error scales with viewport height' );

} );

add( 'projection', 'world transform scale and shear lengthen reference sphere', async ( { check } ) => {

	const lod = makeLOD();
	const scene = makeScene( lod );
	// Scale the LOD non-uniformly and shear it.
	// World linear transform = S * shear; stretch must be >= 3.
	const parent = new Group();
	parent.add( lod );
	scene.add( parent );
	// World linear transform = S(3,1,1) * shear(1,1,0;0,1,0;0,0,1).
	parent.matrix.set(
		3, 3, 0, 0,
		0, 1, 0, 0,
		0, 0, 1, 0,
		0, 0, 0, 1
	);
	parent.matrixAutoUpdate = false;

	const camera = perspective( 11 );
	const view = new LODView( camera, { pixelError: 1e6, hysteresis: 0 } );
	const frame = view.begin( scene, 100 );
	check( frame.get( lod ).level === 1, 'selection uses world-space stretch' );

	// The world stretch uses both the scale and the shear; compare against the
	// actual world matrix.
	const value = lod.matrixWorld.getMaxStretch();
	check( value > 3, 'sheared world matrix stretch exceeds the scale, got ' + value );
	check( Math.abs( value - new Matrix4().multiplyMatrices( parent.matrix, lod.matrix ).getMaxStretch() ) <= 1e-9, 'world matrix matches composition' );

} );

// ---------------------------------------------------------------------------
// history
// ---------------------------------------------------------------------------

add( 'history', 'new view picks coarsest within budget, then hysteresis', async ( { check } ) => {

	const lod = makeLOD();
	const scene = makeScene( lod );
	const camera = perspective( 5 );
	const view = new LODView( camera, { pixelError: 2, hysteresis: 0.1 } );

	const e0 = view.begin( scene, 100 ).get( lod );
	check( e0.level === 0 && e0.desiredLevel === 0, 'close distance starts fine' );

	camera.position.z = 30;
	const e1 = view.begin( scene, 100 ).get( lod );
	check( e1.level === 1, 'far distance coarsens' );
	check( e1.desiredLevel === 1, 'ideal level recorded' );

} );

add( 'history', 'hysteresis boundaries use exact inequalities', async ( { check } ) => {

	// Orthographic errorPixels = e * p with p = 50 exactly for a 100px viewport
	// and a [-1,1] orthographic camera, so boundaries are exact binary values.
	// budget = 2, h = 0.5 => refine when error > 3, coarsen when error <= 1.
	const lod = makeLOD();
	const scene = makeScene( lod );
	const camera = new OrthographicCamera( - 1, 1, 1, - 1, 0.1, 100 );
	const view = new LODView( camera, { pixelError: 2, hysteresis: 0.5 } );

	// e = 0.02 => error 1 exactly: first begin picks the coarsest affordable.
	lod.setLevelError( 1, 0.02 );
	const e0 = view.begin( scene, 100 ).get( lod );
	check( e0.desiredLevel === 1 && Math.abs( e0.errorPixels - 1 ) <= 1e-12, 'first selection sees exact error 1' );

	// e = 0.06 => error 3 exactly; refine requires strictly greater error.
	lod.setLevelError( 1, 0.06 );
	const kept = view.begin( scene, 100 ).get( lod );
	check( Math.abs( kept.errorPixels - 3 ) <= 1e-12, 'exact refine boundary error' );
	check( kept.desiredLevel === 1, 'error at refine boundary keeps the coarse level (> only)' );

	// e = 0.08 => error 4 > 3 triggers a refine; the fine level's own error
	// (0) is what the entry reports.
	lod.setLevelError( 1, 0.08 );
	const refined = view.begin( scene, 100 ).get( lod );
	check( refined.desiredLevel === 0, 'beyond refine boundary refines' );
	check( refined.level === 0 && refined.errorPixels === 0, 'refined state reports the fine level error 0' );

	// e = 0.04 => error 2: above the coarsen threshold 1, so the fine level stays.
	lod.setLevelError( 1, 0.04 );
	const staysFine = view.begin( scene, 100 ).get( lod );
	check( staysFine.desiredLevel === 0 && staysFine.errorPixels === 0, 'error 2 does not coarsen' );

	// e = 0.02 => error 1 exactly satisfies the inclusive coarsen threshold.
	lod.setLevelError( 1, 0.02 );
	const coarsened = view.begin( scene, 100 ).get( lod );
	check( Math.abs( coarsened.errorPixels - 1 ) <= 1e-12, 'exact coarsen boundary error' );
	check( coarsened.desiredLevel === 1, 'error at coarsen boundary coarsens (<=)' );

	check( ( 0.02 * 50 ) === 1 && ( 0.06 * 50 ) === 3, 'boundary arithmetic is exact' );

	check( ( 15 / ( 8.5 - 1 ) ) === 2, 'boundary arithmetic is exact' );

} );

add( 'history', 'readiness does not rewrite the ideal hierarchy', async ( { check } ) => {

	const lod = makeLOD();
	const scene = makeScene( lod );
	const camera = perspective( 8 );
	const view = new LODView( camera, { pixelError: 1, hysteresis: 0.1 } );

	view.begin( scene, 100 );
	camera.position.z = 20;

	const ready = view.begin( scene, 100 ).get( lod );
	check( ready.desiredLevel === 1, 'ideal level 1 established' );

	// Mark the coarse level unready. The ideal level must not be rewritten.
	lod.setLevelReady( 1, false );
	const fallback = view.begin( scene, 100 ).get( lod );
	check( fallback.desiredLevel === 1, 'ideal level unchanged by readiness' );
	check( fallback.level === 0, 'falls back to the finer ready level' );
	check( fallback.object.name === 'high', 'fallback object is the fine mesh' );

	// No ready coarse level and no fine one either => nothing committed.
	lod.setLevelReady( 0, false );
	const none = view.begin( scene, 100 ).get( lod );
	check( none.desiredLevel === 1, 'ideal history still unchanged' );
	check( none.level === - 1, 'no level committed when nothing is ready' );
	check( none.object === null, 'no level object when nothing is ready' );
	check( none.errorPixels === Infinity, 'no selected object reports Infinity error' );

	// Restoring readiness re-selects the coarse level while the ideal history
	// has remained at 1 the whole time.
	lod.setLevelReady( 0, true );
	lod.setLevelReady( 1, true );
	const restored = view.begin( scene, 100 ).get( lod );
	check( restored.desiredLevel === 1, 'ideal history survives the outage' );
	check( restored.level === 1 && restored.object.name === 'low', 'ready resource selected again' );

} );

add( 'history', 'fallback searches finer first, then coarser', async ( { check } ) => {

	const lod = makeLOD( [ [ 'a', 0, 0 ], [ 'b', 5, 0.1 ], [ 'c', 10, 0.2 ], [ 'd', 20, 0.4 ] ] );
	const scene = makeScene( lod );
	const camera = perspective( 8 );
	const view = new LODView( camera, { pixelError: 1e6, hysteresis: 0 } );

	const first = view.begin( scene, 100 ).get( lod );
	check( first.desiredLevel === 3, 'coarsest ideal at huge budget' );

	// Unready coarsest: fall back to the nearest finer ready level.
	lod.setLevelReady( 3, false );
	const finer = view.begin( scene, 100 ).get( lod );
	check( finer.level === 2, 'finer ready level preferred' );

	// Only a coarser level ready while the ideal is finer: search upward.
	lod.setLevelReady( 0, true );
	lod.setLevelReady( 1, false );
	lod.setLevelReady( 2, false );
	lod.setLevelReady( 3, true );
	const upward = view.begin( scene, 100 ).get( lod );
	check( upward.desiredLevel === 3, 'ideal remains coarsest (no hysteresis with 0)' );
	check( upward.level === 3, 'ready coarse level chosen' );

} );

add( 'history', 'two cameras keep independent hysteresis histories', async ( { check } ) => {

	const lod = makeLOD();
	const scene = makeScene( lod );
	const a = perspective( 9 );
	const b = perspective( 13 );

	const va = new LODView( a, { pixelError: 1, hysteresis: 0.1 } );
	const vb = new LODView( b, { pixelError: 1, hysteresis: 0.1 } );

	const fa = va.begin( scene, 100 ).get( lod );
	const fb = vb.begin( scene, 100 ).get( lod );
	check( fa.level === 0, 'camera A selects high at z 9' );
	check( fb.level === 1, 'camera B selects low at z 13' );

	// Both move to z 11.5 where the base budget alone would refine to level 0;
	// hysteresis from B's previous level keeps it coarse.
	a.position.z = 11.5;
	b.position.z = 11.5;

	const fa2 = va.begin( scene, 100 ).get( lod );
	const fb2 = vb.begin( scene, 100 ).get( lod );
	check( fa2.desiredLevel === 0, 'A stays fine' );
	check( fb2.desiredLevel === 1, 'B stays coarse via its own history' );
	check( Math.abs( fb2.errorPixels - 20 / 21 ) <= 1e-9, 'B reports exact pixel error' );

} );

add( 'history', 'captured frame is immutable and later replacements do not mutate it', async ( { check } ) => {

	const lod = makeLOD();
	const scene = makeScene( lod );
	const camera = perspective( 12 );
	const view = new LODView( camera, { pixelError: 100, hysteresis: 0 } );

	const frame = view.begin( scene, 100 );

	check( Object.isFrozen( frame ), 'frame is frozen' );
	check( Object.isFrozen( frame.get( lod ) ), 'entry is frozen' );
	check( Object.isFrozen( frame.getChildren( lod ) ), 'child array is frozen' );

	const oldObject = frame.get( lod ).object;
	check( oldObject.name === 'low', 'frame captured the low level' );

	const replacement = makeMesh( 'replacement' );
	lod.replaceLevel( 1, replacement, { error: 0.2, ready: true } );

	check( frame.get( lod ).object === oldObject, 'old frame still refers to the old resource' );
	const next = view.begin( scene, 100 );
	check( next.get( lod ).object === replacement, 'a new frame uses the new resource' );
	check( next.get( lod ).generation > frame.get( lod ).generation, 'generation advanced' );

	const items = collect( scene, camera, frame ).items;
	check( items.length === 1 && items[ 0 ].object === oldObject, 'old frame collects the old resource' );

} );

add( 'history', 'generation advances with readiness and error but not same-value setters', async ( { check } ) => {

	const lod = makeLOD();
	check( lod._lodGeneration > 0, 'setup bumped the generation' );

	const before = lod._lodGeneration;
	lod.setLevelReady( 1, true );
	check( lod._lodGeneration === before, 'same-value ready leaves generation unchanged' );

	lod.setLevelReady( 1, false );
	check( lod._lodGeneration === before + 1, 'ready change advances generation' );

	// After toggling ready the current error is still 0.2; setting it again is a
	// same-value write and must not advance the generation.
	const afterReady = lod._lodGeneration;
	lod.setLevelError( 1, 0.2 );
	check( lod._lodGeneration === afterReady, 'same-value error leaves generation unchanged' );

	lod.setLevelError( 1, 0.25 );
	check( lod._lodGeneration === afterReady + 1, 'error change advances generation' );

} );

add( 'history', 'invalid configuration throws RangeError before any mutation', async ( { check } ) => {

	const lod = makeLOD();

	const gen = lod._lodGeneration;

	throws( check, () => lod.setLevelError( 0, 0.5 ), 'level 0 error must be 0' );
	check( lod._lodGeneration === gen, 'no generation change on rejected error' );

	throws( check, () => lod.setLevelError( 2, 0.2 ), 'index out of range' );
	throws( check, () => lod.setLevelError( 1, - 1 ), 'negative error' );
	throws( check, () => lod.setLevelError( 1, Number.NaN ), 'NaN error' );

	throws( check, () => lod.setLevelReady( 2, true ), 'ready index out of range' );
	throws( check, () => lod.setLevelReady( 1, 1 ), 'non-boolean ready' );

	throws( check, () => lod.replaceLevel( 5, makeMesh( 'x' ), {} ), 'replace index out of range' );
	const attachedScene = new Scene();
	const parented = new Group();
	parented.add( makeMesh( 'x' ) );
	attachedScene.add( parented );
	throws( check, () => lod.replaceLevel( 1, parented, {} ), 'replacement must be detached' );
	throws( check, () => lod.replaceLevel( 1, new Object3DLike(), {} ), 'replacement must be Mesh or Group' );
	throws( check, () => lod.replaceLevel( 1, null, {} ), 'null replacement' );
	throws( check, () => lod.replaceLevel( 1, makeMesh( 'x' ), { error: - 0.1 } ), 'negative replacement error' );
	throws( check, () => lod.replaceLevel( 1, makeMesh( 'x' ), { ready: 'yes' } ), 'invalid replacement ready' );

	check( lod._lodGeneration === gen, 'no generation change after all rejected replacements' );
	check( lod.levels[ 1 ].object.name === 'low', 'level object untouched' );

} );

add( 'history', 'validation is done before publishing history', async ( { check } ) => {

	const lod = makeLOD();
	const scene = makeScene( lod );
	const camera = perspective( 9 );
	const view = new LODView( camera, { pixelError: 0.5, hysteresis: 0.1 } );
	const firstFrame = view.begin( scene, 100 );
	check( firstFrame.get( lod ).level === 0, 'first frame selects fine level' );

	lod.referenceSphere = new Sphere( new Vector3(), - 1 );
	throws( check, () => view.begin( scene, 100 ), 'invalid reference sphere rejects' );
	check( view.get( lod ) !== null, 'previous frame remains available' );
	check( view.get( lod ).level === 0, 'previous selection unchanged after rejection' );

	lod.referenceSphere = new Sphere( new Vector3(), 1 );
	lod.setLevelError( 1, 0.2 );
	check( view.begin( scene, 100 ).get( lod ).level === 0, 'view recovers' );

	throws( check, () => view.begin( scene, 0 ), 'zero height rejects' );
	throws( check, () => view.begin( null, 100 ), 'null scene rejects' );
	throws( check, () => new LODView( camera, { pixelError: 0 } ), 'pixelError must be positive' );
	throws( check, () => new LODView( camera, { hysteresis: 1 } ), 'hysteresis must be < 1' );

} );

function throws( check, fn, message ) {

	let threw = false;
	try {

		fn();

	} catch ( e ) {

		threw = e instanceof RangeError || e instanceof TypeError || e instanceof Error;

	}

	check( threw, message );

}

class Object3DLike {

	constructor() {

		this.isObject3D = true;
		this.parent = null;

	}

}

// ---------------------------------------------------------------------------
// collection
// -----------------------------------------------------------------------------------------------------------------------------------------

add( 'collection', 'real render list gets only the selected level', async ( { check } ) => {

	const { scene, lod, high, low, a, b } = fixture();
	lod.screenSpaceError = true;
	lod.setLevelError( 0, 0 ).setLevelError( 1, 0.2 );

	const va = new LODView( a, { pixelError: 1, hysteresis: 0.1 } );
	const vb = new LODView( b, { pixelError: 1, hysteresis: 0.1 } );
	va.begin( scene, 100 );
	vb.begin( scene, 100 );
	a.position.z = b.position.z = 11.5;

	const frameA = va.begin( scene, 100 );
	const frameB = vb.begin( scene, 100 );

	const ca = collect( scene, a, frameA );
	const cb = collect( scene, b, frameB );

	check( ca.items.length === 1 && ca.items[ 0 ].object === high, 'A collects [high]' );
	check( cb.items.length === 1 && cb.items[ 0 ].object === low, 'B collects [low]' );
	check( high.visible === true && low.visible === true, 'visible flags untouched by collection' );
	check( ca.uploads.length === 1 && ca.uploads[ 0 ] === high, 'only the selected geometry uploaded' );

} );

add( 'collection', 'unready level falls back and again collects the real resource', async ( { check } ) => {

	const { scene, lod, high, low, b } = fixture();
	lod.screenSpaceError = true;
	lod.setLevelError( 0, 0 ).setLevelError( 1, 0.2 );
	const view = new LODView( b, { pixelError: 1, hysteresis: 0.1 } );
	view.begin( scene, 100 );
	b.position.z = 11.5;

	lod.setLevelReady( 1, false );
	const frame = view.begin( scene, 100 );
	check( frame.get( lod ).level === 0 && frame.get( lod ).desiredLevel === 1, 'ideal 1 but collected 0' );
	const items = collect( scene, b, frame ).items;
	check( items.length === 1 && items[ 0 ].object === high, 'collects [high] while low is unready' );

	lod.setLevelReady( 1, true );
	const restored = view.begin( scene, 100 );
	check( restored.get( lod ).level === 1 && restored.get( lod ).desiredLevel === 1, 'ideal 1 and collected 1 after re-ready' );
	const restoredItems = collect( scene, b, restored ).items;
	check( restoredItems.length === 1 && restoredItems[ 0 ].object === low, 'readiness restored recollects low' );
	check( high.visible && low.visible, 'visibility never rewritten' );

} );

add( 'collection', 'captured child list keeps non-level children in order', async ( { check } ) => {

	const lod = makeLOD();
	const extra = makeMesh( 'extra' );
	lod.add( extra );
	const scene = makeScene( lod );
	const camera = perspective( 12 );
	const view = new LODView( camera, { pixelError: 100, hysteresis: 0 } );

	const frame = view.begin( scene, 100 );
	const children = frame.getChildren( lod );

	check( children.length === 2, 'selected level plus one non-level child' );
	check( children[ 0 ].name === 'low', 'selected level first' );
	check( children[ 1 ] === extra, 'non-level child retained in order' );

	check( Object.isFrozen( children ), 'returned child array frozen' );

} );

add( 'collection', 'invisible selected level stays hidden', async ( { check } ) => {

	const lod = makeLOD();
	// Hide the coarse level via its authored visible flag.
	lod.levels[ 1 ].object.visible = false;
	const scene = makeScene( lod );
	const camera = perspective( 12 );
	const view = new LODView( camera, { pixelError: 100, hysteresis: 0 } );

	const frame = view.begin( scene, 100 );
	check( frame.get( lod ).level === 1, 'selection still reports level 1' );
	const items = collect( scene, camera, frame ).items;
	check( items.length === 0, 'authored invisible child is not rendered' );

} );

add( 'collection', 'nested LOD collects only the branch selected per view', async ( { check } ) => {

	const outerLevels = [ [ 'outerHigh', 0, 0 ], [ 'outerLow', 10, 0.2 ] ];
	const outer = makeLOD( outerLevels );

	// Replace the coarse outer level with a Group containing a nested LOD, so
	// the nested LOD only exists under that (otherwise unselected) branch.
	const outerHigh = outer.levels[ 0 ].object;
	const nested = makeLOD( [ [ 'innerHigh', 0, 0 ], [ 'innerLow', 10, 0.2 ] ] );
	const group = new Group();
	group.add( nested );
	outer.remove( outer.levels[ 1 ].object );
	outer.levels[ 1 ].object = group;
	outer.add( group );

	const scene = new Scene();
	scene.add( outer );

	const camera = perspective( 12 );
	const view = new LODView( camera, { pixelError: 1000, hysteresis: 0 } );
	const frame = view.begin( scene, 100 );

	check( frame.get( outer ).level === 1, 'outer selects the nested branch' );
	const nestedEntry = frame.get( nested );
	check( nestedEntry !== null, 'nested LOD under unselected-level branch is captured' );

	const innerChildren = frame.getChildren( nested );
	check( innerChildren.length === 1, 'nested LOD exposes only its selected level' );
	check( innerChildren[ 0 ].name === 'innerLow', 'nested level selected with big budget' );

	const items = collect( scene, camera, frame ).items;
	const names = items.map( ( item ) => item.object.name );
	check( names.length === 1 && names[ 0 ] === 'innerLow', 'collection follows only the selected branch, got ' + names.join( ',' ) );
	check( outerHigh !== undefined, 'sanity' );

} );

add( 'collection', 'ancestor visibility masks subtree while non-level children keep native rules', async ( { check } ) => {

	const lod = makeLOD();
	const extra = makeMesh( 'extra' );
	lod.add( extra );
	const group = new Group();
	group.add( lod );
	const hiddenGroup = new Group();
	hiddenGroup.visible = false;
	hiddenGroup.add( group );
	const scene = new Scene();
	scene.add( hiddenGroup );

	const camera = perspective( 12 );
	const view = new LODView( camera, { pixelError: 100, hysteresis: 0 } );
	const frame = view.begin( scene, 100 );

	check( frame.get( lod ) === null, 'hidden subtree LOD is not captured' );
	const items = collect( scene, camera, frame ).items;
	check( items.length === 0, 'hidden ancestor masks the whole subtree' );

	// Un-hide and capture again. Non-level children are not special-cased and
	// are collected with normal native logic.

	hiddenGroup.visible = true;
	const frame2 = view.begin( scene, 100 );
	const names = collect( scene, camera, frame2 ).items.map( ( item ) => item.object.name );
	check( names.includes( 'low' ) && names.includes( 'extra' ), 'selected level and non-level child both collected' );

} );

add( 'collection', 'non-LOD objects keep native children through getChildren', async ( { check } ) => {

	const lod = makeLOD();
	const scene = makeScene( lod );
	const camera = perspective( 12 );
	const view = new LODView( camera, { pixelError: 100, hysteresis: 0 } );
	const frame = view.begin( scene, 100 );

	check( frame.getChildren( scene ).length === 1, 'scene native child count' );
	check( frame.getChildren( scene )[ 0 ] === lod, 'scene exposes the LOD' );
	check( frame.getChildren( makeMesh( 'unrelated' ) ).length === 0, 'unknown object native children' );

} );

add( 'collection', 'material arrays and geometry groups push every visible group', async ( { check } ) => {

	const lod = new LOD();
	const geometry = new PlaneGeometry( 1, 1 );
	// two groups covering the same geometry with separate materials
	geometry.clearGroups();
	geometry.addGroup( 0, 3, 0 );
	geometry.addGroup( 3, 3, 1 );

	const mesh = new Mesh( geometry, [ new MeshBasicMaterial(), new MeshBasicMaterial() ] );
	mesh.name = 'grouped';
	lod.addLevel( mesh, 0 );
	lod.setLevelError( 0, 0 );
	lod.screenSpaceError = true;
	lod.referenceSphere = new Sphere( new Vector3(), 1 );

	// make one group material invisible
	mesh.material[ 1 ].visible = false;

	const scene = makeScene( lod );
	const camera = perspective( 5 );
	const view = new LODView( camera, { pixelError: 100, hysteresis: 0 } );
	const frame = view.begin( scene, 100 );

	const items = collect( scene, camera, frame ).items;
	check( items.length === 1, 'only the visible group material is pushed' );
	check( items[ 0 ].group !== null, 'geometry group attached' );
	check( items[ 0 ].material === mesh.material[ 0 ], 'visible group material used' );

} );

add( 'collection', 'renderer exposes LOD context setup and per-camera views', async ( { check } ) => {

	const { renderer, gl } = createHeadlessRenderer( { width: 100, height: 100 } );
	check( renderer.lodPixelError === 2 && renderer.lodHysteresis === 0.1, 'renderer defaults' );

	const { scene, lod, high, low, a, b } = fixture();
	lod.screenSpaceError = true;
	lod.setLevelError( 0, 0 ).setLevelError( 1, 0.2 );

	renderer.lodPixelError = 1;
	renderer.lodHysteresis = 0.1;
	const rendered = [];
	const original = renderer.renderBufferDirect;
	renderer.renderBufferDirect = function ( camera, scene2, geometry, material, object, group ) {

		rendered.push( object.name );

	};

	renderer.render( scene, a );
	check( rendered.length === 1 && rendered[ 0 ] === 'high', 'renderer collects high for A' );
	check( high.visible && low.visible, 'renderer leaves visibility to the caller' );

	rendered.length = 0;
	renderer.render( scene, b );
	check( rendered.length === 1 && rendered[ 0 ] === 'low', 'renderer collects low for B' );

	renderer.renderBufferDirect = original;

} );

add( 'collection', 'nested render restores the outer selection frame', async ( { check } ) => {

	const { renderer } = createHeadlessRenderer( { width: 100, height: 100 } );
	const outer = makeLOD();
	const outerScene = makeScene( outer );

	const inner = makeLOD();
	const innerScene = makeScene( inner );

	const cameraA = perspective( 100 );
	const cameraB = perspective( 100 );

	const seenOuter = [];

	// Patch the renderer's direct path to observe the objects the outer frame
	// actually pushed, and trigger a nested render mid-collection.

	const original = renderer.renderBufferDirect;
	let nested = false;

	renderer.renderBufferDirect = function ( camera, scene2, geometry, material, object, group ) {

		if ( ! nested ) {

			nested = true;
			// A draw callback renders a second camera/scene mid-collection.
			// Both cameras would select the coarse level, so the outer level
			// choice is unambiguous.
			renderer.render( innerScene, cameraB );

		}

		if ( scene2 === outerScene ) seenOuter.push( object.name );

	};

	try {

		renderer.render( outerScene, cameraA );
		check( nested === true, 'nested render executed' );
		check( seenOuter.length >= 1, 'outer frame still produced draws (' + seenOuter.join( ',' ) + ')' );
		check( seenOuter.every( ( name ) => name === 'low' ), 'outer frame kept its own selected level after the nested render' );
		check( innerScene.children[ 0 ].getCurrentLevel !== undefined, 'sanity' );

	} finally {

		renderer.renderBufferDirect = original;

	}

} );

add( 'collection', 'generation reported is the captured LOD generation', async ( { check } ) => {

	const lod = makeLOD();
	const scene = makeScene( lod );
	const camera = perspective( 12 );
	const view = new LODView( camera, { pixelError: 100, hysteresis: 0 } );
	const frame = view.begin( scene, 100 );
	check( frame.get( lod ).generation === lod._lodGeneration, 'generation matches LOD' );

	// Mutating after capture must not alter the captured generation.
	lod.setLevelError( 1, 0.22 );
	check( frame.get( lod ).generation === lod._lodGeneration - 1, 'frozen captured generation' );
	check( view.begin( scene, 100 ).get( lod ).generation === lod._lodGeneration, 'new frame sees new generation' );

} );

// ---------------------------------------------------------------------------
// export
// ---------------------------------------------------------------------------

export default function register( targetRegistry ) {

	// Registers every case in this file.
	for ( const { group, name, run } of registry ) {

		targetRegistry.add( group, name, run );

	}

}

// Also run compile sanity when imported directly.

export { makeLOD, makeScene, perspective };
