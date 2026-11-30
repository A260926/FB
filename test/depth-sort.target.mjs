import {
	Matrix4,
	Scene,
	PerspectiveCamera,
	InstancedBufferGeometry,
	BufferAttribute,
	StorageBufferAttribute,
	StorageInstancedBufferAttribute,
	MeshBasicNodeMaterial,
	BasicNodeLibrary,
	WGSLNodeBuilder
} from 'three/webgpu';
import { storage, instanceIndex } from 'three/tsl';
import { DepthSortedInstances } from '../examples/jsm/gpgpu/DepthSortedInstances.js';
import { createComputeDevice } from '../task_support/compute-device.mjs';

// ---------------------------------------------------------------------------
// Shared helpers
// ---------------------------------------------------------------------------

/** Structural equality for arrays of numbers and nested arrays. */
function deepEqual( a, b ) {

	return JSON.stringify( a ) === JSON.stringify( b );

}

/** True when calling `fn` throws. */
function throws( fn ) {

	try {

		fn();
		return false;

	} catch {

		return true;

	}

}

const orderOf = ( device, sorter, n ) => Array.from( device.read( sorter.orderAttribute ) ).slice( 0, n );

/**
 * Independent scalar stable sort over the same view-space depth the GPU uses.
 * three.js stores matrices column-major, so view-space z uses row 2, i.e.
 * elements 2, 6, 10, 14. Values are rounded to f32 to match shader arithmetic.
 */
function referenceOrder( positionData, matrix, count ) {

	const m = matrix.elements;
	const f32 = ( x ) => new Float32Array( [ x ] )[ 0 ];
	const depths = [];

	for ( let i = 0; i < count; i ++ ) {

		const x = positionData[ i * 4 ];
		const y = positionData[ i * 4 + 1 ];
		const z = positionData[ i * 4 + 2 ];
		const w = positionData[ i * 4 + 3 ];

		depths.push(
			f32( f32( f32( f32( m[ 2 ] * x ) + f32( m[ 6 ] * y ) ) + f32( m[ 10 ] * z ) ) + f32( m[ 14 ] * w ) )
		);

	}

	return Array.from( { length: count }, ( _, i ) => i )
		.sort( ( a, b ) => depths[ a ] < depths[ b ] ? -1 : depths[ a ] > depths[ b ] ? 1 : a - b );

}

/**
 * Stable "over" blend applied in the produced order, so a wrong order changes
 * the accumulated color and can be asserted against the scalar reference.
 */
function referenceBlend( positionData, colorData, matrix, count ) {

	const order = referenceOrder( positionData, matrix, count );
	let r = 0, g = 0, b = 0;

	for ( const i of order ) {

		r += colorData[ i * 3 ] * ( 1 - r );
		g += colorData[ i * 3 + 1 ] * ( 1 - g );
		b += colorData[ i * 3 + 2 ] * ( 1 - b );

	}

	return [ r, g, b ];

}

function makeSorter( data, capacity, workgroupSize ) {

	const positions = new StorageBufferAttribute( new Float32Array( data ), 4 );
	const positionsNode = storage( positions, 'vec4' ).toReadOnly();
	const sorter = new DepthSortedInstances( positionsNode, capacity, { workgroupSize } );

	return { sorter, positions, positionsNode };

}

// ---------------------------------------------------------------------------
// rank group: stable ordering, ties, signed zeros and identity preservation
// ---------------------------------------------------------------------------

const rankCases = [];

function rank( name, fn ) { rankCases.push( { group: 'rank', name, run: fn } ); }

rank( 'orders-by-ascending-view-depth', ( check ) => {

	const n = 64;
	const data = new Float32Array( n * 4 );

	for ( let i = 0; i < n; i ++ ) data.set( [ i % 4, 0, ( i * 37 ) % 53 - 26, 1 ], i * 4 );

	const { sorter } = makeSorter( data, n, 32 );
	const device = createComputeDevice();
	const matrix = new Matrix4();

	sorter.sort( device.renderer, matrix, n );

	const actual = orderOf( device, sorter, n );
	check( deepEqual( actual, referenceOrder( data, matrix, n ) ), 'order matches the scalar reference' );
	check( new Set( actual ).size === n, 'the result is a permutation of every index' );
	sorter.dispose();

} );

rank( 'keeps-input-order-for-equal-depth', ( check ) => {

	const n = 48;
	const data = new Float32Array( n * 4 );

	for ( let i = 0; i < n; i ++ ) data.set( [ i, 0, 9, 1 ], i * 4 );

	const { sorter } = makeSorter( data, n, 64 );
	const device = createComputeDevice();

	sorter.sort( device.renderer, new Matrix4(), n );

	check( deepEqual( orderOf( device, sorter, n ), Array.from( { length: n }, ( _, i ) => i ) ), 'equal depths keep the identity order' );
	sorter.dispose();

} );

rank( 'treats-positive-and-negative-zero-as-equal', ( check ) => {

	const n = 16;
	const data = new Float32Array( n * 4 );
	const zeros = [ 0, -0, -0, 0, +0, -0, 0, -0, -0, +0, 0, 0, -0, +0, -0, 0 ];

	for ( let i = 0; i < n; i ++ ) data.set( [ i, 0, zeros[ i ], 1 ], i * 4 );

	const { sorter } = makeSorter( data, n, 32 );
	const device = createComputeDevice();

	sorter.sort( device.renderer, new Matrix4(), n );

	check( deepEqual( orderOf( device, sorter, n ), Array.from( { length: n }, ( _, i ) => i ) ), '+0 and -0 are treated as the same key' );
	sorter.dispose();

} );

rank( 'orders-negative-before-positive-depths', ( check ) => {

	const n = 20;
	const data = new Float32Array( n * 4 );
	const table = [ 5, -9, 0, 12, -1, 7, -100, 3, -0, 42 ];

	for ( let i = 0; i < n; i ++ ) data.set( [ 0, 0, table[ i % table.length ], 1 ], i * 4 );

	const { sorter } = makeSorter( data, n, 32 );
	const device = createComputeDevice();
	const matrix = new Matrix4();

	sorter.sort( device.renderer, matrix, n );

	const actual = orderOf( device, sorter, n );
	check( deepEqual( actual, referenceOrder( data, matrix, n ) ), 'signed depth ordering matches the reference' );
	check( actual[ 0 ] % 10 === 6, 'the most negative depth (-100) sorts first' );
	sorter.dispose();

} );

rank( 'matches-a-non-identity-model-view-matrix', ( check ) => {

	const n = 77;
	const data = new Float32Array( n * 4 );

	for ( let i = 0; i < n; i ++ ) data.set( [ ( i % 5 ) - 2, Math.floor( i / 5 ), ( i % 11 ) - 5, 1 ], i * 4 );

	const matrix = new Matrix4().makeRotationY( 0.63 ).multiply( new Matrix4().makeTranslation( 4, -1, 13 ) );
	const { sorter } = makeSorter( data, n, 32 );
	const device = createComputeDevice();

	sorter.sort( device.renderer, matrix, n );

	check( deepEqual( orderOf( device, sorter, n ), referenceOrder( data, matrix, n ) ), 'rotated/translated matrix gives the reference order' );
	sorter.dispose();

} );

rank( 'stays-stable-across-repeated-sorts', ( check ) => {

	const n = 90;
	const data = new Float32Array( n * 4 );
	const table = [ 2, 2, -3, 0, -0, 2, 7 ];

	for ( let i = 0; i < n; i ++ ) data.set( [ i % 3, 0, table[ i % table.length ], 1 ], i * 4 );

	const { sorter } = makeSorter( data, n, 32 );
	const device = createComputeDevice();
	const matrix = new Matrix4();

	for ( let rep = 0; rep < 3; rep ++ ) {

		sorter.sort( device.renderer, matrix, n );
		check( deepEqual( orderOf( device, sorter, n ), referenceOrder( data, matrix, n ) ), `repeated sort ${ rep } stays correct` );

	}

	sorter.dispose();

} );

rank( 'shrink-and-grow-does-not-read-stale-residuals', ( check ) => {

	const n = 128;
	const data = new Float32Array( n * 4 );

	for ( let i = 0; i < n; i ++ ) data.set( [ i % 6, 0, ( i % 17 ) - 8, 1 ], i * 4 );

	const { sorter } = makeSorter( data, n, 64 );
	const device = createComputeDevice();
	const matrix = new Matrix4();

	sorter.sort( device.renderer, matrix, 120 );
	sorter.sort( device.renderer, matrix, 5 );
	sorter.sort( device.renderer, matrix, 128 );

	check( deepEqual( orderOf( device, sorter, 128 ), referenceOrder( data, matrix, 128 ) ), 'growing after shrinking ignores earlier residuals' );
	sorter.dispose();

} );

rank( 'zero-live-count-submits-no-dispatches', ( check ) => {

	const n = 8;
	const data = new Float32Array( n * 4 ).fill( 1 );
	const { sorter } = makeSorter( data, n, 32 );
	const device = createComputeDevice();

	sorter.sort( device.renderer, new Matrix4(), 0 );
	check( device.records.length === 0, 'a zero live count produces no dispatch' );
	sorter.dispose();

} );

rank( 'rejects-invalid-arguments-before-any-dispatch', ( check ) => {

	const data = new Float32Array( 8 * 4 ).fill( 1 );
	const { positionsNode } = makeSorter( data, 8, 32 );
	const device = createComputeDevice();

	check( throws( () => new DepthSortedInstances( positionsNode, 0 ) ), 'capacity must be positive' );
	check( throws( () => new DepthSortedInstances( positionsNode, 8, { workgroupSize: 16 } ) ), 'workgroup size must be 32, 64 or 128' );

	const sorter = new DepthSortedInstances( positionsNode, 8 );

	check( throws( () => sorter.sort( device.renderer, {}, 8 ) ), 'a Matrix4 is required' );
	check( throws( () => sorter.sort( device.renderer, new Matrix4(), 9 ) ), 'live count above capacity is rejected' );
	check( throws( () => sorter.sort( device.renderer, new Matrix4(), -2 ) ), 'negative live count is rejected' );
	check( device.records.length === 0, 'validation never triggered a dispatch' );
	sorter.dispose();

} );

rank( 'never-mutates-the-borrowed-positions', ( check ) => {

	const n = 24;
	const source = new Float32Array( n * 4 );

	for ( let i = 0; i < n; i ++ ) source.set( [ i, i + 0.5, -i, 1 ], i * 4 );

	const snapshot = new Float32Array( source );
	const positions = new StorageBufferAttribute( source, 4 );
	const positionsNode = storage( positions, 'vec4' ).toReadOnly();
	const sorter = new DepthSortedInstances( positionsNode, n, { workgroupSize: 32 } );
	const device = createComputeDevice();

	sorter.sort( device.renderer, new Matrix4().makeTranslation( 0, 0, 2 ), n );

	check( deepEqual( Array.from( positions.array ), Array.from( snapshot ) ), 'the borrowed position buffer is untouched' );
	sorter.dispose();

} );

// ---------------------------------------------------------------------------
// scan group: hierarchical prefix scan across multiple scan layers and tiles
// ---------------------------------------------------------------------------

const scanCases = [];

function scan( name, fn ) { scanCases.push( { group: 'scan', name, run: fn } ); }

scan( 'single-workgroup-input-scans-correctly', ( check ) => {

	const n = 40; // two blocks at workgroup size 32, one scan tile per bin
	const data = new Float32Array( n * 4 );

	for ( let i = 0; i < n; i ++ ) data.set( [ 0, 0, i % 3 === 0 ? -1 : 1, 1 ], i * 4 );

	const { sorter } = makeSorter( data, n, 32 );
	const device = createComputeDevice();

	sorter.sort( device.renderer, new Matrix4(), n );
	check( deepEqual( orderOf( device, sorter, n ), referenceOrder( data, new Matrix4(), n ) ), 'single-tile scan order is correct' );
	sorter.dispose();

} );

scan( 'multiple-scan-tiles-per-bin-are-joined', ( check ) => {

	const n = 2000; // 63 blocks at wg 32 -> two tiles per bin, two scan levels
	const data = new Float32Array( n * 4 );

	for ( let i = 0; i < n; i ++ ) data.set( [ i % 13, ( i * 7 ) % 17, ( ( i * 2654435761 ) % 97 ) - 48, 1 ], i * 4 );

	for ( const workgroupSize of [ 32, 64, 128 ] ) {

		const { sorter } = makeSorter( data, n, workgroupSize );
		const device = createComputeDevice();
		const matrix = new Matrix4().makeRotationY( 0.21 );

		sorter.sort( device.renderer, matrix, n );
		check(
			deepEqual( orderOf( device, sorter, n ), referenceOrder( data, matrix, n ) ),
			`multi-tile order is correct at workgroup size ${ workgroupSize }`
		);
		sorter.dispose();

	}

} );

scan( 'multi-level-scan-with-partial-deepest-tile', ( check ) => {

	// 4096 elements at workgroup size 32 give 128 blocks, so each 16-bin
	// column spans four workgroup-sized tiles and requires a second scan level
	// whose deepest tile is partial (four totals per bin).
	const n = 4096;
	const workgroupSize = 32;
	const data = new Float32Array( n * 4 );

	for ( let i = 0; i < n; i ++ ) data.set( [ 0, 0, ( i % 23 ) - 11, 1 ], i * 4 );

	const { sorter } = makeSorter( data, n, workgroupSize );
	const device = createComputeDevice();
	const matrix = new Matrix4().makeTranslation( 0, 0, 5 );

	check( sorter._scanLevels === 2, 'the column scan descends through two levels' );
	check( sorter._tileCounts[ 0 ] === 4, 'level zero scans four tiles per bin' );
	check( sorter._tileCounts[ 1 ] === 1, 'the deepest level holds a single tile per bin' );
	sorter.sort( device.renderer, matrix, n );
	check( deepEqual( orderOf( device, sorter, n ), referenceOrder( data, matrix, n ) ), 'multi-level scan order is correct' );
	sorter.dispose();

} );

scan( 'partial-final-workgroup-participates-in-every-barrier', ( check ) => {

	const n = 973;
	const workgroupSize = 64;
	const data = new Float32Array( n * 4 );

	for ( let i = 0; i < n; i ++ ) data.set( [ 0, 0, ( i % 7 ) - 3, 1 ], i * 4 );

	const { sorter } = makeSorter( data, n, workgroupSize );
	const device = createComputeDevice();
	const matrix = new Matrix4();

	sorter.sort( device.renderer, matrix, n );
	// The lockstep scheduler rejects divergent barriers and missing barriers;
	// reaching here with zero races proves every tail lane joined all barriers.
	const blockCount = Math.ceil( n / workgroupSize );
	const blockKernels = device.records.filter( ( r ) =>
		r.name.startsWith( 'DepthSortHistogram' ) || r.name.startsWith( 'DepthSortScatter' )
	);
	check( blockKernels.every( ( r ) => r.grid[ 0 ] === blockCount ), 'block kernels dispatch ceil(n/wg) workgroups' );
	check( deepEqual( orderOf( device, sorter, n ), referenceOrder( data, matrix, n ) ), 'partial-tail order is correct' );
	sorter.dispose();

} );

scan( 'global-bin-offsets-cover-all-elements', ( check ) => {

	const n = 1500;
	const data = new Float32Array( n * 4 );

	for ( let i = 0; i < n; i ++ ) data.set( [ 0, 0, ( i % 5 ) - 2, 1 ], i * 4 );

	const { sorter } = makeSorter( data, n, 32 );
	const device = createComputeDevice();

	sorter.sort( device.renderer, new Matrix4(), n );

	const order = orderOf( device, sorter, n );
	check( new Set( order ).size === n, 'scatter targets are unique and cover every element' );
	check( Math.max( ...order ) === n - 1, 'no target escapes the live range' );
	sorter.dispose();

} );

scan( 'scatter-uses-local-rank-not-atomic-ordering', ( check ) => {

	// A bin with many members in one block: the local rank scan must place them
	// in strict input order even though they all share the same digit.
	const n = 32;
	const data = new Float32Array( n * 4 );

	for ( let i = 0; i < n; i ++ ) data.set( [ 0, 0, i % 2, 1 ], i * 4 );

	const { sorter } = makeSorter( data, n, 32 );
	const device = createComputeDevice();
	const matrix = new Matrix4();

	sorter.sort( device.renderer, matrix, n );
	check( deepEqual( orderOf( device, sorter, n ), referenceOrder( data, matrix, n ) ), 'rank-based scatter order is correct' );

	const scatterShaders = device.records
		.filter( ( r ) => r.name.startsWith( 'DepthSortScatter' ) )
		.map( ( r ) => r.shader );

	check( scatterShaders.length === 8, 'one scatter kernel is generated per radix round' );
	for ( const shader of scatterShaders ) {

		check( shader.includes( 'workgroupBarrier' ), 'the rank scan is barrier separated' );
		check( shader.includes( 'atomic' ) === false, 'scatter never uses atomics for placement' );

	}

	sorter.dispose();

} );

// ---------------------------------------------------------------------------
// render group: real TSL/WGSL node builder, bindings and back-to-front blend
// ---------------------------------------------------------------------------

const renderCases = [];

function render( name, fn ) { renderCases.push( { group: 'render', name, run: fn } ); }

/**
 * Builds a vertex shader through the real WGSLNodeBuilder with the sorted
 * order indirection and returns the builder so bindings can be inspected.
 */
function buildVertexMaterial( sorter, positionData, colorData, count, renderer ) {

	const positionInstanced = new StorageInstancedBufferAttribute( new Float32Array( positionData ), 4 );
	const colorInstanced = new StorageInstancedBufferAttribute( new Float32Array( colorData ), 3 );
	const positionsRead = storage( positionInstanced, 'vec4' ).toReadOnly();
	const colorsRead = storage( colorInstanced, 'vec3' ).toReadOnly();

	const geometry = new InstancedBufferGeometry();
	geometry.setAttribute( 'position', new BufferAttribute( new Float32Array( [ 0, 0, 0 ] ), 3 ) );
	geometry.instanceCount = count;

	const material = new MeshBasicNodeMaterial();
	// Both payloads resolve through the same sorted instance index, so geometry
	// and color can never drift out of alignment.
	material.positionNode = positionsRead.element( sorter.orderRead.element( instanceIndex ) ).xyz;
	material.colorNode = colorsRead.element( sorter.orderRead.element( instanceIndex ) );

	const object = { material, geometry, isSkinnedMesh: false, isBatchedMesh: false };

	renderer.library = new BasicNodeLibrary();
	renderer.toneMapping = 0;
	renderer.currentColorSpace = 'srgb';
	renderer.getRenderTarget = () => null;
	renderer.getMRT = () => null;
	renderer.depth = true;
	renderer.currentSamples = 0;
	renderer.getOutputRenderTarget = () => null;
	renderer.lighting = { enabled: false };

	const builder = new WGSLNodeBuilder( object, renderer );
	builder.material = material;
	builder.camera = new PerspectiveCamera();
	builder.scene = new Scene();
	builder.lightsNode = null;
	builder.environmentNode = null;
	builder.fogNode = null;
	builder.clippingContext = null;
	builder.build();

	return { builder, material, geometry };

}

render( 'produces-a-vertex-shader-indexing-a-u32-order-array', ( check ) => {

	const n = 24;
	const positionData = new Float32Array( n * 4 );
	const colorData = new Float32Array( n * 3 );

	for ( let i = 0; i < n; i ++ ) {

		positionData.set( [ i % 3, 0, ( i % 5 ) - 2, 1 ], i * 4 );
		colorData.set( [ i / n, 1 - i / n, ( i * 17 ) % n / n ], i * 3 );

	}

	const { sorter } = makeSorter( positionData, n, 32 );
	const device = createComputeDevice();
	sorter.sort( device.renderer, new Matrix4().makeTranslation( 0, 0, 4 ), n );

	const { builder } = buildVertexMaterial( sorter, positionData, colorData, n, device.renderer );

	check( builder.vertexShader.includes( '@vertex' ), 'a vertex entry point is emitted' );
	check( /array<\s*u32/.test( builder.vertexShader ), 'the order buffer is declared as an array<u32>' );
	check( builder.vertexShader.includes( 'instanceIndex' ), 'the shader reads the instance index builtin' );

	const storageBindings = builder.getBindings()
		.flatMap( ( group ) => group.bindings )
		.filter( ( binding ) => binding.isStorageBuffer );

	check( storageBindings.length >= 3, 'order, position and color storage buffers are all bound' );
	sorter.dispose();

} );

render( 'order-attribute-and-read-node-keep-their-identity', ( check ) => {

	const n = 16;
	const data = new Float32Array( n * 4 );

	for ( let i = 0; i < n; i ++ ) data.set( [ 0, 0, -i, 1 ], i * 4 );

	const { sorter } = makeSorter( data, n, 32 );
	const device = createComputeDevice();
	const orderAttribute = sorter.orderAttribute;
	const orderRead = sorter.orderRead;

	check( orderRead.value === orderAttribute, 'orderRead wraps the public order attribute' );

	sorter.sort( device.renderer, new Matrix4(), n );
	sorter.sort( device.renderer, new Matrix4().makeTranslation( 1, 1, 1 ), n );

	check( sorter.orderAttribute === orderAttribute, 'the attribute instance is stable across sorts' );
	check( sorter.orderRead === orderRead, 'the read node instance is stable across sorts' );
	sorter.dispose();

} );

render( 'blended-color-matches-the-scalar-stable-reference', ( check ) => {

	const n = 60;
	const positionData = new Float32Array( n * 4 );
	const colorData = new Float32Array( n * 3 );

	for ( let i = 0; i < n; i ++ ) {

		positionData.set( [ ( i % 4 ) - 1.5, 0, ( i % 7 ) - 3, 1 ], i * 4 );
		colorData.set( [ ( i * 11 ) % n / n, ( i * 23 ) % n / n, ( i * 37 ) % n / n ], i * 3 );

	}

	const matrix = new Matrix4().makeRotationY( 0.4 ).multiply( new Matrix4().makeTranslation( 0, 0, 8 ) );
	const { sorter } = makeSorter( positionData, n, 32 );
	const device = createComputeDevice();

	sorter.sort( device.renderer, matrix, n );
	const order = Array.from( device.read( sorter.orderAttribute ) ).slice( 0, n );

	// Blend in the GPU-produced order.
	let r = 0, g = 0, b = 0;
	for ( const i of order ) {

		r += colorData[ i * 3 ] * ( 1 - r );
		g += colorData[ i * 3 + 1 ] * ( 1 - g );
		b += colorData[ i * 3 + 2 ] * ( 1 - b );

	}

	const expected = referenceBlend( positionData, colorData, matrix, n );
	check(
		deepEqual( [ r, g, b ].map( ( x ) => x.toFixed( 6 ) ), expected.map( ( x ) => x.toFixed( 6 ) ) ),
		'back-to-front blending in the GPU order matches the stable reference'
	);
	sorter.dispose();

} );

render( 'every-dispatched-kernel-runs-real-wgsl-without-races', ( check ) => {

	const n = 130;
	const data = new Float32Array( n * 4 );

	for ( let i = 0; i < n; i ++ ) data.set( [ 0, 0, ( i % 9 ) - 4, 1 ], i * 4 );

	const { sorter } = makeSorter( data, n, 32 );
	const device = createComputeDevice();

	sorter.sort( device.renderer, new Matrix4(), n );

	check( device.records.length > 0, 'the pipeline dispatched real compute nodes' );
	for ( const record of device.records ) {

		check( record.shader.includes( '@compute' ), `${ record.name } is WGSL compute source` );
		check( Array.isArray( record.grid ) && record.grid.length === 3, `${ record.name } recorded its dispatch grid` );
		check( record.builder !== undefined, `${ record.name } went through the WGSLNodeBuilder` );

	}

	sorter.dispose();

} );

// ---------------------------------------------------------------------------
// Runner
// ---------------------------------------------------------------------------

const groups = { rank: rankCases, scan: scanCases, render: renderCases };
const allCases = [ ...rankCases, ...scanCases, ...renderCases ];

export { groups };
export default allCases;

export async function run( check ) {

	for ( const groupName of [ 'rank', 'scan', 'render' ] ) {

		for ( const testCase of groups[ groupName ] ) {

			await testCase.run( check );
			check( true, `${ groupName }/${ testCase.name }` );

		}

	}

}
