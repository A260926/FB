// Headless / browser-agnostic example for the stable GPU depth sort.
//
// It builds an InstancedBufferGeometry whose per-instance position and color
// are read through the sorted order attribute, runs the real DepthSortedInstances
// compute pipeline through a renderer-like device and also builds a real
// NodeMaterial vertex shader with the WGSLNodeBuilder. When given an output
// path it writes { order, shaders, vertexShader } as JSON.
//
// In a browser the same nodes can be assigned directly to a material:
//
//   material.positionNode = instancePositions.element( sorted.orderRead.element( instanceIndex ) ).xyz;
//   material.colorNode = instanceColors.element( sorted.orderRead.element( instanceIndex ) );

import { writeFileSync } from 'node:fs';
import {
	Matrix4,
	Scene,
	PerspectiveCamera,
	InstancedBufferGeometry,
	BufferAttribute,
	StorageInstancedBufferAttribute,
	MeshBasicNodeMaterial,
	BasicNodeLibrary,
	WGSLNodeBuilder
} from 'three/webgpu';
import { storage, instanceIndex } from 'three/tsl';
import { DepthSortedInstances } from './jsm/gpgpu/DepthSortedInstances.js';
import { createComputeDevice } from '../task_support/compute-device.mjs';

const outputPath = process.argv[ 2 ];

// ---------------------------------------------------------------------------
// Instance data: deliberately includes equal depths (including +0/-0) and a
// non-identity model-view matrix so stability and the full 32-bit key path
// are both exercised.
// ---------------------------------------------------------------------------

const instanceCount = 24;
const positionData = new Float32Array( instanceCount * 4 );
const colorData = new Float32Array( instanceCount * 3 );

// Two clusters share a depth value; depth 0 mixes positive and negative zero.
const depthTable = [ 0, -0, 2.5, 2.5, -1.25, 0, 4, -4, -0, 2.5 ];

for ( let i = 0; i < instanceCount; i ++ ) {

	const depth = depthTable[ i % depthTable.length ];

	positionData.set( [ ( i % 4 ) - 1.5, Math.floor( i / 4 ) - 2.5, depth, 1 ], i * 4 );

	// Distinct per-instance color so a misaligned index is immediately visible.
	colorData.set( [ ( i * 7 ) % 256 / 255, ( i * 13 ) % 256 / 255, ( i * 29 ) % 256 / 255 ], i * 3 );

}

const positionAttribute = new StorageInstancedBufferAttribute( positionData, 4 );
const colorAttribute = new StorageInstancedBufferAttribute( colorData, 3 );

// Borrowed, read-only storage nodes. The sorter never writes these.
const positionsNode = storage( positionAttribute, 'vec4' ).toReadOnly();
const colorsNode = storage( colorAttribute, 'vec3' ).toReadOnly();

const modelViewMatrix = new Matrix4()
	.makeRotationY( 0.4 )
	.multiply( new Matrix4().makeTranslation( 1.5, -0.5, 6.0 ) );

// ---------------------------------------------------------------------------
// Run the real compute pipeline on the headless device.
// ---------------------------------------------------------------------------

const sorted = new DepthSortedInstances( positionsNode, instanceCount, { workgroupSize: 32 } );
const device = createComputeDevice();

sorted.sort( device.renderer, modelViewMatrix, instanceCount );

const order = Array.from( device.read( sorted.orderAttribute ) ).slice( 0, instanceCount );

// A second sort with a different matrix proves repeated sorts and uniform
// updates keep producing a valid permutation.
sorted.sort(
	device.renderer,
	new Matrix4().makeRotationY( -0.7 ).multiply( new Matrix4().makeTranslation( 0, 0, 9 ) ),
	instanceCount
);

const secondOrder = Array.from( device.read( sorted.orderAttribute ) ).slice( 0, instanceCount );

// Independent scalar reference, using three.js column-major row-2 indices.
const referenceOrder = ( () => {

	const m = modelViewMatrix.elements;
	const depths = positionData
		.filter( ( _, i ) => i % 4 === 2 )
	.map( ( z, i ) => {

		const x = positionData[ i * 4 ];
		const y = positionData[ i * 4 + 1 ];
		const w = positionData[ i * 4 + 3 ];

		return new Float32Array( [ m[ 2 ] * x + m[ 6 ] * y + m[ 10 ] * z + m[ 14 ] * w ] )[ 0 ];

	} );

	const indices = Array.from( { length: instanceCount }, ( _, i ) => i );

	indices.sort( ( a, b ) => depths[ a ] < depths[ b ] ? -1 : depths[ a ] > depths[ b ] ? 1 : a - b );

	return indices;

} )();

if ( JSON.stringify( order ) !== JSON.stringify( referenceOrder ) ) {

	throw new Error( 'depth-sorted-instances example: computed order does not match the scalar reference.' );

}

// ---------------------------------------------------------------------------
// Build a real NodeMaterial vertex shader that consumes the sorted order.
// Both geometry and material data flow through orderRead.element( instanceIndex ),
// guaranteeing a single instance index drives both position and color.
// ---------------------------------------------------------------------------

const geometry = new InstancedBufferGeometry();
geometry.setAttribute( 'position', new BufferAttribute( new Float32Array( [ 0, 0, 0 ] ), 3 ) );
geometry.instanceCount = instanceCount;

const material = new MeshBasicNodeMaterial();
material.positionNode = positionsNode.element( sorted.orderRead.element( instanceIndex ) ).xyz;
material.colorNode = colorsNode.element( sorted.orderRead.element( instanceIndex ) );

const object = { material, geometry, isSkinnedMesh: false, isBatchedMesh: false };
const renderer = device.renderer;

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

const vertexShader = builder.vertexShader;

// Every compute dispatch produced a WGSL source with a compute entry point.

if ( vertexShader.includes( '@vertex' ) === false || /array<\s*u32/.test( vertexShader ) === false ) {

	throw new Error( 'depth-sorted-instances example: vertex shader is missing the sorted u32 order buffer.' );

}

// Every compute dispatch produced a WGSL source with a compute entry point.
const shaders = device.records.map( ( record ) => record.shader );

if ( shaders.some( ( shader ) => shader.includes( '@compute' ) === false ) ) {

	throw new Error( 'depth-sorted-instances example: a dispatched kernel is missing its @compute entry point.' );

}

const result = { order, secondOrder, shaders, vertexShader };

if ( outputPath ) {

	writeFileSync( outputPath, JSON.stringify( result ) );

}

sorted.dispose();

export { order, secondOrder, shaders, vertexShader, referenceOrder };
