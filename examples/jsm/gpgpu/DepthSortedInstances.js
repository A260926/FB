import { Matrix4 } from 'three';
import { StorageBufferAttribute } from 'three/webgpu';
import { storage, uniform } from 'three/tsl';
import { buildDepthSortKernels, scanTileCounts } from './DepthSortKernels.js';

const VALID_WORKGROUP_SIZES = new Set( [ 32, 64, 128 ] );

/**
 * A WebGPU-only, fully stable depth sort for transparent instancing.
 *
 * Given a borrowed storage buffer of local-space instance centers, every
 * {@link DepthSortedInstances#sort} computes a permutation of the active
 * instance indices ordered by ascending view-space depth (`z` of the center
 * transformed by the supplied model-view matrix). Instances with equal depth
 * keep their original relative order, so back-to-front color blending does not
 * flicker between frames.
 *
 * The sort is a stable least-significant-digit radix sort over the full 32-bit
 * depth key: eight passes of four bits each. It runs entirely on the GPU - the
 * host array of the borrowed position buffer is never read, nothing is copied
 * back to the CPU and no CPU sorting or depth quantization is involved.
 *
 * ```js
 * const sorted = new DepthSortedInstances( positionsStorageNode, capacity );
 * sorted.sort( renderer, modelViewMatrix, liveCount );
 *
 * // sorted.orderRead holds the original instance indices, back to front.
 * geometry.positionNode = positionsRead.element( sorted.orderRead.element( instanceIndex ) ).xyz;
 * ```
 *
 * Resource ownership: the `positions` node and its attribute are borrowed and
 * are never disposed or modified. All other storage buffers and compute nodes
 * are owned by this instance and are released by {@link DepthSortedInstances#dispose}.
 *
 * @three_import import { DepthSortedInstances } from 'three/addons/gpgpu/DepthSortedInstances.js';
 */
class DepthSortedInstances {

	/**
	 * Constructs a new depth sorter.
	 *
	 * @param {StorageBufferNode} positions - A borrowed read-only `vec4` storage node whose first `capacity` elements hold the local-space instance centers (`w = 1`).
	 * @param {number} capacity - The maximum number of instances. A positive integer.
	 * @param {Object} [options={}] - Options.
	 * @param {number} [options.workgroupSize=64] - The compute workgroup size. One of `32`, `64` or `128`.
	 */
	constructor( positions, capacity, { workgroupSize = 64 } = {} ) {

		if ( positions === null || typeof positions !== 'object' || positions.isStorageBufferNode !== true ) {

			throw new Error( 'DepthSortedInstances: "positions" must be a StorageBufferNode.' );

		}

		if ( positions.nodeType !== 'vec4' ) {

			throw new Error( 'DepthSortedInstances: "positions" must be a vec4 storage node.' );

		}

		if ( Number.isInteger( capacity ) !== true || capacity <= 0 ) {

			throw new Error( 'DepthSortedInstances: "capacity" must be a positive integer.' );

		}

		if ( VALID_WORKGROUP_SIZES.has( workgroupSize ) !== true ) {

			throw new Error( 'DepthSortedInstances: "workgroupSize" must be 32, 64 or 128.' );

		}

		/**
		 * The borrowed read-only storage node holding the local-space instance
		 * centers. Its contents and host array are never modified.
		 *
		 * @type {StorageBufferNode}
		 */
		this.positions = positions;

		/**
		 * The maximum number of sortable instances.
		 *
		 * @type {number}
		 */
		this.capacity = capacity;

		/**
		 * The workgroup size used by every compute kernel.
		 *
		 * @type {number}
		 */
		this.workgroupSize = workgroupSize;

		const wg = workgroupSize;
		const blockCount = Math.ceil( capacity / wg );

		/**
		 * The storage attribute backing {@link DepthSortedInstances#orderRead}.
		 * After a sort, its first `liveCount` entries are the original instance
		 * indices in ascending view-space depth order.
		 *
		 * @type {StorageBufferAttribute}
		 */
		this.orderAttribute = new StorageBufferAttribute( new Uint32Array( capacity ), 1, Uint32Array );

		/**
		 * A read-only storage node over {@link DepthSortedInstances#orderAttribute}.
		 * Its identity, and the identity of its underlying attribute, stay
		 * stable across sorts.
		 *
		 * @type {StorageBufferNode}
		 */
		this.orderRead = storage( this.orderAttribute, 'uint' ).toReadOnly();

		// Writable view of the order buffer, plus the ping-pong partners.
		this._orderWrite = storage( this.orderAttribute, 'uint' );
		this._pingAttribute = new StorageBufferAttribute( new Uint32Array( capacity ), 1, Uint32Array );
		this._pingNode = storage( this._pingAttribute, 'uint' );

		this._key0Attribute = new StorageBufferAttribute( new Uint32Array( capacity ), 1, Uint32Array );
		this._key1Attribute = new StorageBufferAttribute( new Uint32Array( capacity ), 1, Uint32Array );
		this._key0Node = storage( this._key0Attribute, 'uint' );
		this._key1Node = storage( this._key1Attribute, 'uint' );

		// Block histograms (one 16-bin row per element block) and their
		// transposed, per-bin exclusive-prefix columns.
		const histogramLength = blockCount * 16;

		this._histogramAttribute = new StorageBufferAttribute( new Uint32Array( histogramLength ), 1, Uint32Array );
		this._columnAttribute = new StorageBufferAttribute( new Uint32Array( histogramLength ), 1, Uint32Array );
		this._histogramNode = storage( this._histogramAttribute, 'uint' );
		this._columnNode = storage( this._columnAttribute, 'uint' );

		// Global per-bin totals: reduced counts going in, exclusive global bin
		// offsets coming out of the totals scan.
		this._totalsAttribute = new StorageBufferAttribute( new Uint32Array( 16 ), 1, Uint32Array );
		this._totalsNode = storage( this._totalsAttribute, 'uint' );

		// Hierarchical per-bin scan state. The tile totals of level k live in
		// scanPool[k] and also form the element buffer of level k + 1. The
		// deepest level writes a single unused total per bin.
		const tileCounts = scanTileCounts( blockCount, wg );
		this._scanLevels = tileCounts.length;
		this._tileCounts = tileCounts;
		this._scanPool = [];
		this._scanPoolAttributes = [];

		for ( let level = 0; level < tileCounts.length; level ++ ) {

			const length = 16 * tileCounts[ level ];
			const attribute = new StorageBufferAttribute( new Uint32Array( length ), 1, Uint32Array );

			this._scanPoolAttributes.push( attribute );
			this._scanPool.push( storage( attribute, 'uint' ) );

		}

		// Per-sort parameters. Both uniforms are fed through object-update
		// callbacks: the NodeFrame runs them before each dispatch so the fresh
		// model-view matrix and live count are repacked into the uniform buffer
		// without rebuilding any node.
		this._modelView = new Matrix4();
		this._liveCount = capacity;
		this._modelViewUniform = uniform( new Matrix4(), 'mat4' ).onObjectUpdate( () => this._modelView );
		this._liveCountUniform = uniform( capacity, 'uint' ).onObjectUpdate( () => this._liveCount );

		this._kernels = null;
		this._disposed = false;

	}

	/**
	 * Builds the compute nodes lazily on the first sort.
	 *
	 * @private
	 */
	_buildKernels() {

		this._kernels = buildDepthSortKernels( {
			workgroupSize: this.workgroupSize,
			capacity: this.capacity,
			tileCounts: this._tileCounts,
			positionsNode: this.positions,
			orderNode: this._orderWrite,
			pingNode: this._pingNode,
			key0Node: this._key0Node,
			key1Node: this._key1Node,
			histogramNode: this._histogramNode,
			columnNode: this._columnNode,
			totalsNode: this._totalsNode,
			scanPool: this._scanPool,
			modelViewUniform: this._modelViewUniform,
			liveCountUniform: this._liveCountUniform
		} );

	}

	/**
	 * Sorts the active instances by ascending view-space depth.
	 *
	 * @param {Renderer} renderer - The current WebGPU renderer.
	 * @param {Matrix4} modelViewMatrix - The object-to-view-space matrix of this frame.
	 * @param {number} [liveCount=capacity] - The number of active instances, an integer in `[0, capacity]`.
	 * @return {DepthSortedInstances} A reference to this instance.
	 */
	sort( renderer, modelViewMatrix, liveCount = this.capacity ) {

		if ( this._disposed === true ) {

			throw new Error( 'DepthSortedInstances: cannot sort after dispose().' );

		}

		if ( renderer === null || typeof renderer !== 'object' || renderer.backend === undefined || renderer.backend === null ) {

			throw new Error( 'DepthSortedInstances: "renderer" must be a renderer with a backend.' );

		}

		if ( renderer.backend.isWebGPUBackend !== true ) {

			throw new Error( 'DepthSortedInstances: only the WebGPU backend is supported.' );

		}

		if ( modelViewMatrix === null || typeof modelViewMatrix !== 'object' || modelViewMatrix.isMatrix4 !== true ) {

			throw new Error( 'DepthSortedInstances: "modelViewMatrix" must be a Matrix4.' );

		}

		if ( Number.isInteger( liveCount ) !== true || liveCount < 0 || liveCount > this.capacity ) {

			throw new Error( 'DepthSortedInstances: "liveCount" must be an integer in [0, capacity].' );

		}

		// Zero active instances: nothing to dispatch and no residual data to clear.
		if ( liveCount === 0 ) return this;

		if ( this._kernels === null ) this._buildKernels();

		this._modelView.copy( modelViewMatrix );
		this._liveCount = liveCount;

		const {
			keyKernel,
			histogramKernels,
			transposeKernel,
			localScanKernels,
			addKernels,
			totalsReduceKernel,
			totalsScanKernel,
			scatterKernels,
			radixRounds
		} = this._kernels;

		renderer.compute( keyKernel );

		for ( let round = 0; round < radixRounds; round ++ ) {

			// Histogram of this 4-bit digit, one block row per workgroup.
			renderer.compute( histogramKernels[ round ] );

			// Rearrange the block rows into per-bin columns, then run the
			// hierarchical exclusive prefix over them.
			renderer.compute( transposeKernel );

			for ( let level = 0; level < this._scanLevels; level ++ ) {

				renderer.compute( localScanKernels[ level ] );

			}

			for ( let level = this._scanLevels - 2; level >= 0; level -- ) {

				renderer.compute( addKernels[ level ] );

			}

			// Reduce the 16 global bin totals and turn them into exclusive
			// global bin offsets, then scatter with the stable local ranks.
			renderer.compute( totalsReduceKernel );
			renderer.compute( totalsScanKernel );
			renderer.compute( scatterKernels[ round ] );

		}

		return this;

	}

	/**
	 * Frees the GPU resources owned by this instance. The borrowed
	 * `positions` node keeps working. Calling this method more than once is
	 * safe.
	 */
	dispose() {

		if ( this._disposed === true ) return;

		this._disposed = true;

		this.orderAttribute.dispose();
		this._pingAttribute.dispose();
		this._key0Attribute.dispose();
		this._key1Attribute.dispose();
		this._histogramAttribute.dispose();
		this._columnAttribute.dispose();
		this._totalsAttribute.dispose();

		for ( const attribute of this._scanPoolAttributes ) attribute.dispose();

		if ( this._kernels !== null ) {

			this._kernels.keyKernel.dispose();
			this._kernels.transposeKernel.dispose();
			this._kernels.totalsReduceKernel.dispose();
			this._kernels.totalsScanKernel.dispose();

			for ( const node of this._kernels.histogramKernels ) node.dispose();
			for ( const node of this._kernels.scatterKernels ) node.dispose();
			for ( const node of this._kernels.localScanKernels ) node.dispose();
			for ( const node of this._kernels.addKernels ) node.dispose();

		}

	}

}

export { DepthSortedInstances };
