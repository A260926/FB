import {
	Fn,
	If,
	Loop,
	uint,
	float,
	instanceIndex,
	invocationLocalIndex,
	workgroupId,
	workgroupArray,
	workgroupBarrier,
	atomicAdd,
	atomicLoad,
	atomicStore,
	floatBitsToUint,
	bitAnd,
	bitNot,
	bitOr,
	shiftRight,
	notEqual
} from 'three/tsl';

const BIN_COUNT = 16;
const RADIX_BITS = 4;
const RADIX_ROUNDS = 8;
const SIGN_FLIP = uint( 0x80000000 );

/**
 * Builds the TSL compute nodes of the stable LSD radix sort used by
 * {@link DepthSortedInstances}. Global synchronization is expressed entirely
 * through separate dispatches:
 *
 * - one key kernel transforms the borrowed local positions into order-preserving
 *   32-bit keys and materializes the identity permutation,
 * - per radix round: block histograms, a transpose into per-bin columns, a
 *   hierarchical per-bin exclusive prefix scan, a reduction + scan of the 16
 *   global bin totals and finally the stable scatter run as independent
 *   dispatches,
 * - keys and indices ping-pong between two storage buffers; after the eighth
 *   round the sorted indices always land back in the public order attribute.
 *
 * The scatter slot of an element in block `g` with digit `b` and input-order
 * local rank `r` is
 *
 *   globalOffset[ b ] + columnPrefix[ b ][ g ] + r
 *
 * where `globalOffset[b]` is the total amount of elements in smaller bins and
 * `columnPrefix[b][g]` counts same-bin elements of earlier blocks. Nothing in
 * the stable placement relies on atomic ordering; atomics are only used to
 * count histogram occurrences.
 *
 * Every barrier sits in workgroup-uniform control flow, including the lanes of
 * the partially filled last workgroup: kernels that contain barriers are
 * dispatched with explicit grids and guard their work with `if` instead of
 * returning early.
 *
 * @private
 * @param {Object} params - The pre-allocated buffers and uniforms.
 * @return {Object} The built compute nodes and the dispatch plan.
 */
export function buildDepthSortKernels( {
	workgroupSize,
	capacity,
	tileCounts,
	positionsNode,
	orderNode,
	pingNode,
	key0Node,
	key1Node,
	histogramNode,
	columnNode,
	totalsNode,
	scanPool,
	modelViewUniform,
	liveCountUniform
} ) {

	const wg = workgroupSize;
	const blockCount = Math.ceil( capacity / wg );
	const elementGrid = [ blockCount, 1, 1 ];
	const flatCount = blockCount * BIN_COUNT;
	const blockCountLiteral = uint( blockCount );
	const binCountLiteral = uint( BIN_COUNT );
	const scanLevels = tileCounts.length;

	// Maps an IEEE-754 f32 onto a u32 whose unsigned ordering matches the
	// floating point ordering: negatives are complemented into the low half,
	// non-negatives get their sign bit set into the high half. Signed zeros
	// are normalized to +0 first, so +0 and -0 produce the same key and keep
	// their input order.
	const depthKey = ( positionNode ) => {

		const viewZ = modelViewUniform.mul( positionNode ).z.toVar( 'viewZ' );
		const normalizedZ = notEqual( viewZ, float( 0.0 ) ).select( viewZ, float( 0.0 ) ).toVar( 'normalizedZ' );
		const bits = floatBitsToUint( normalizedZ ).toVar( 'depthBits' );
		const isNegative = bits.greaterThanEqual( SIGN_FLIP ).toVar( 'isNegative' );

		return isNegative.select( bitNot( bits ), bitOr( bits, SIGN_FLIP ) );

	};

	//
	// Key kernel: view-space depth keys + identity permutation. The dispatch
	// always covers every capacity lane; inactive lanes simply skip their work
	// through the live-count guard, so no early return splits the kernel.
	//
	const keyKernel = Fn( () => {

		If( instanceIndex.lessThan( liveCountUniform ), () => {

			key0Node.element( instanceIndex ).assign( depthKey( positionsNode.element( instanceIndex ) ) );
			orderNode.element( instanceIndex ).assign( instanceIndex );

		} );

	} )().compute( elementGrid, [ wg ] ).setName( 'DepthSortKeys' );

	//
	// Histogram kernel: one workgroup per element block. The shared 16 counters
	// are zeroed, incremented with workgroup atomics and published through
	// barriers, so every block publishes a freshly zeroed histogram row.
	//
	const buildHistogramKernel = ( keyNode, round ) => {

		const shift = uint( round * RADIX_BITS );
		const counts = workgroupArray( 'uint', BIN_COUNT ).toAtomic().setName( 'DepthSortBinCounts' );
		const digits = workgroupArray( 'uint', wg ).setName( 'DepthSortDigits' );

		return Fn( () => {

			digits.element( invocationLocalIndex ).assign( uint( BIN_COUNT ) );

			If( instanceIndex.lessThan( liveCountUniform ), () => {

				const key = keyNode.element( instanceIndex ).toVar( 'histKey' );
				const digit = bitAnd( shiftRight( key, shift ), uint( BIN_COUNT - 1 ) ).toVar( 'histDigit' );

				digits.element( invocationLocalIndex ).assign( digit );

			} );

			workgroupBarrier();

			Loop( { start: uint( 0 ), end: uint( BIN_COUNT ), type: 'uint', name: 'clearBin' }, ( { clearBin } ) => {

				If( invocationLocalIndex.equal( clearBin ), () => {

					atomicStore( counts.element( clearBin ), uint( 0 ) );

				} );

			} );

			workgroupBarrier();

			If( digits.element( invocationLocalIndex ).lessThan( uint( BIN_COUNT ) ), () => {

				atomicAdd( counts.element( digits.element( invocationLocalIndex ) ), uint( 1 ) );

			} );

			workgroupBarrier();

			Loop( { start: uint( 0 ), end: uint( BIN_COUNT ), type: 'uint', name: 'publishBin' }, ( { publishBin } ) => {

				If( invocationLocalIndex.equal( publishBin ), () => {

					histogramNode.element( workgroupId.x.mul( uint( BIN_COUNT ) ).add( publishBin ) )
						.assign( atomicLoad( counts.element( publishBin ) ) );

				} );

			} );

		} )().compute( elementGrid, [ wg ] ).setName( `DepthSortHistogram_${ round }` );

	};

	//
	// Transpose kernel. The histogram is laid out as block rows of 16 bins;
	// scattering needs the per-bin columns instead, so element
	// `block * 16 + bin` is copied to `bin * blockCount + block`. Both buffers
	// hold blockCount * 16 entries and are fully rewritten every round. This
	// kernel has no barriers, so count-based tail guarding is safe.
	//
	const transposeKernel = Fn( () => {

		const block = instanceIndex.div( binCountLiteral ).toVar( 'transposeBlock' );
		const bin = instanceIndex.mod( binCountLiteral ).toVar( 'transposeBin' );

		columnNode.element( bin.mul( blockCountLiteral ).add( block ) )
			.assign( histogramNode.element( block.mul( binCountLiteral ).add( bin ) ) );

	} )().compute( flatCount, [ wg ] ).setName( 'DepthSortTranspose' );

	// Hillis-Steele inclusive scan inside one workgroup tile. Every lane takes
	// part in every barrier; inactive lanes hold zero so they never contribute.
	const buildTileScan = ( tile ) => {

		Loop(
			{ start: uint( 1 ), end: uint( wg ), type: 'uint', condition: '<', update: '<<= 1', name: 'step' },
			( { step } ) => {

				const inclusive = invocationLocalIndex.greaterThanEqual( step )
					.select(
						tile.element( invocationLocalIndex ).add( tile.element( invocationLocalIndex.sub( step ) ) ),
						tile.element( invocationLocalIndex )
					).toVar( 'inclusive' );

				workgroupBarrier();
				tile.element( invocationLocalIndex ).assign( inclusive );
				workgroupBarrier();

			}
		);

	};

	//
	// Per-bin local exclusive scan. The grid has one workgroup per (bin, tile)
	// pair, which keeps every tile inside its bin column and makes the scan a
	// plain scan: bin boundaries can never split a tile. Padding lanes (the
	// partially filled last tile) contribute zero.
	//
	// Level 0 scans the transposed columns directly; deeper levels scan the
	// previous level's tile totals. `segmentLength` is the number of entries
	// per bin in the input, `tileCount` the number of tiles per bin.
	//
	const buildPerBinLocalScanKernel = ( inNode, outNode, totalsNode, segmentLength, tileCount, tag ) => {

		const tile = workgroupArray( 'uint', wg ).setName( 'DepthSortScanTile' );
		const segmentLiteral = uint( segmentLength );
		const tileCountLiteral = uint( tileCount );
		const grid = [ BIN_COUNT * tileCount, 1, 1 ];

		return Fn( () => {

			const bin = workgroupId.x.div( tileCountLiteral ).toVar( 'scanBin' );
			const tileIndex = workgroupId.x.mod( tileCountLiteral ).toVar( 'scanTileIndex' );
			const position = tileIndex.mul( uint( wg ) ).add( invocationLocalIndex ).toVar( 'scanPosition' );
			const flatIndex = bin.mul( segmentLiteral ).add( position ).toVar( 'scanFlatIndex' );
			const active = position.lessThan( segmentLiteral ).toVar( 'scanActive' );

			tile.element( invocationLocalIndex ).assign(
				active.select( inNode.element( flatIndex ), uint( 0 ) )
			);

			workgroupBarrier();

			buildTileScan( tile );

			If( active, () => {

				const exclusive = invocationLocalIndex.equal( uint( 0 ) )
					.select( uint( 0 ), tile.element( invocationLocalIndex.sub( uint( 1 ) ) ) );

				outNode.element( flatIndex ).assign( exclusive );

			} );

			If( invocationLocalIndex.equal( uint( 0 ) ), () => {

				totalsNode.element( bin.mul( tileCountLiteral ).add( tileIndex ) )
					.assign( tile.element( uint( wg - 1 ) ) );

			} );

		} )().compute( grid, [ wg ] ).setName( `DepthSortLocalScan_${ tag }` );

	};

	//
	// Adds the exclusive prefix of earlier tiles back onto every element of a
	// bin column. One workgroup per (bin, tile) pair, same index mapping as the
	// local scan.
	//
	const buildPerBinAddKernel = ( outNode, prefixNode, segmentLength, tileCount, tag ) => {

		const segmentLiteral = uint( segmentLength );
		const tileCountLiteral = uint( tileCount );
		const grid = [ BIN_COUNT * tileCount, 1, 1 ];

		return Fn( () => {

			const bin = workgroupId.x.div( tileCountLiteral ).toVar( 'addBin' );
			const tileIndex = workgroupId.x.mod( tileCountLiteral ).toVar( 'addTileIndex' );
			const position = tileIndex.mul( uint( wg ) ).add( invocationLocalIndex ).toVar( 'addPosition' );
			const active = position.lessThan( segmentLiteral );

			If( active, () => {

				const flatIndex = bin.mul( segmentLiteral ).add( position );
				const tilePrefix = prefixNode.element( bin.mul( tileCountLiteral ).add( tileIndex ) );

				outNode.element( flatIndex ).addAssign( tilePrefix );

			} );

		} )().compute( grid, [ wg ] ).setName( `DepthSortScanAdd_${ tag }` );

	};

	//
	// Bin totals reduction: one workgroup per bin. Each workgroup walks the
	// blocks in workgroup-sized tiles, scans each tile and accumulates the tile
	// totals in workgroup memory. Only the last active lane updates the
	// accumulator per tile and every update is barrier separated, so the
	// reduction needs no atomics and has no data races.
	//
	const totalsReduceKernel = Fn( () => {

		const bin = workgroupId.x.toVar( 'reduceBin' );
		const tileValues = workgroupArray( 'uint', wg ).setName( 'DepthSortReduceTile' );
		const accumulator = workgroupArray( 'uint', 1 ).setName( 'DepthSortReduceAcc' );

		If( invocationLocalIndex.equal( uint( 0 ) ), () => {

			accumulator.element( uint( 0 ) ).assign( uint( 0 ) );

		} );

		workgroupBarrier();

		Loop(
			{ start: uint( 0 ), end: uint( blockCount ), type: 'uint', name: 'tileBase', update: `+= ${ wg }` },
			( { tileBase } ) => {

				const blockIndex = tileBase.add( invocationLocalIndex ).toVar( 'reduceBlockIndex' );

				tileValues.element( invocationLocalIndex ).assign(
					blockIndex.lessThan( uint( blockCount ) )
						.select( histogramNode.element( blockIndex.mul( binCountLiteral ).add( bin ) ), uint( 0 ) )
				);

				workgroupBarrier();

				buildTileScan( tileValues );

				// The inclusive tile sum sits at the last active lane of the
				// tile: lane ( wg - 1 ) for a full tile, otherwise the lane of
				// the final valid block. The index is uniform over the
				// workgroup, so the barrier below is reached by every lane and
				// exactly one lane updates the accumulator.
				const remaining = uint( blockCount ).sub( tileBase ).toVar( 'reduceRemaining' );
				const lastLane = remaining.greaterThan( uint( wg ) )
					.select( uint( wg - 1 ), remaining.sub( uint( 1 ) ) )
					.toVar( 'reduceLastLane' );

				If( invocationLocalIndex.equal( lastLane ), () => {

					accumulator.element( uint( 0 ) ).addAssign( tileValues.element( invocationLocalIndex ) );

				} );

				workgroupBarrier();

			}
		);

		If( invocationLocalIndex.equal( uint( 0 ) ), () => {

			totalsNode.element( bin ).assign( accumulator.element( uint( 0 ) ) );

		} );

	} )().compute( [ BIN_COUNT, 1, 1 ], [ wg ] ).setName( 'DepthSortBinTotals' );

	//
	// Exclusive scan of the 16 global bin totals. Only the first 16 lanes hold
	// values, but the whole workgroup takes part in every barrier. The scanned
	// totals are the global bin offsets used directly by the scatter kernel.
	//
	const totalsScanKernel = Fn( () => {

		const tile = workgroupArray( 'uint', wg ).setName( 'DepthSortTotalsScan' );

		tile.element( invocationLocalIndex ).assign(
			invocationLocalIndex.lessThan( binCountLiteral )
				.select( totalsNode.element( invocationLocalIndex ), uint( 0 ) )
		);

		workgroupBarrier();

		buildTileScan( tile );

		If( invocationLocalIndex.lessThan( binCountLiteral ), () => {

			const exclusive = invocationLocalIndex.equal( uint( 0 ) )
				.select( uint( 0 ), tile.element( invocationLocalIndex.sub( uint( 1 ) ) ) );

			totalsNode.element( invocationLocalIndex ).assign( exclusive );

		} );

	} )().compute( [ 1, 1, 1 ], [ wg ] ).setName( 'DepthSortBinOffsetScan' );

	//
	// Scatter kernel. The destination of each active element is
	//
	//   totals[ digit ] + column[ digit * blockCount + block ] + localRank
	//
	// where localRank is the count of same-bin elements that precede it in
	// input order inside its own block. The rank is a barrier-separated
	// inclusive scan of per-bin predicates, never an atomic ordering.
	//
	const buildScatterKernel = ( srcKeyNode, srcIndexNode, dstKeyNode, dstIndexNode, round ) => {

		const shift = uint( round * RADIX_BITS );
		const digits = workgroupArray( 'uint', wg ).setName( 'DepthSortScatterDigits' );
		const ranks = workgroupArray( 'uint', wg ).setName( 'DepthSortLocalRanks' );
		const scanTile = workgroupArray( 'uint', wg ).setName( 'DepthSortRankScan' );

		return Fn( () => {

			digits.element( invocationLocalIndex ).assign( uint( BIN_COUNT ) );

			If( instanceIndex.lessThan( liveCountUniform ), () => {

				const key = srcKeyNode.element( instanceIndex ).toVar( 'scatterKey' );
				const digit = bitAnd( shiftRight( key, shift ), uint( BIN_COUNT - 1 ) ).toVar( 'scatterDigit' );

				digits.element( invocationLocalIndex ).assign( digit );

			} );

			workgroupBarrier();

			Loop( { start: uint( 0 ), end: uint( BIN_COUNT ), type: 'uint', name: 'rankBin' }, ( { rankBin } ) => {

				scanTile.element( invocationLocalIndex ).assign(
					digits.element( invocationLocalIndex ).equal( rankBin ).select( uint( 1 ), uint( 0 ) )
				);

				workgroupBarrier();

				buildTileScan( scanTile );

				If( digits.element( invocationLocalIndex ).equal( rankBin ), () => {

					ranks.element( invocationLocalIndex ).assign( scanTile.element( invocationLocalIndex ).sub( uint( 1 ) ) );

				} );

				workgroupBarrier();

			} );

			If( instanceIndex.lessThan( liveCountUniform ), () => {

				const digit = digits.element( invocationLocalIndex ).toVar( 'scatterDigitOut' );
				const sameBinEarlierBlocks = columnNode.element( digit.mul( blockCountLiteral ).add( workgroupId.x ) ).toVar( 'sameBinEarlierBlocks' );
				const globalBinOffset = totalsNode.element( digit ).toVar( 'globalBinOffset' );
				const target = globalBinOffset.add( sameBinEarlierBlocks ).add( ranks.element( invocationLocalIndex ) ).toVar( 'scatterTarget' );

				dstKeyNode.element( target ).assign( srcKeyNode.element( instanceIndex ) );
				dstIndexNode.element( target ).assign( srcIndexNode.element( instanceIndex ) );

			} );

		} )().compute( elementGrid, [ wg ] ).setName( `DepthSortScatter_${ round }` );

	};

	//
	// Hierarchical per-bin scan kernels. Level 0 scans the transposed columns;
	// every further level scans the previous level's tile totals. The deepest
	// level has one tile per bin, so it needs no add pass while unwinding.
	//
	const localScanKernels = [];
	const addKernels = [];

	for ( let level = 0; level < scanLevels; level ++ ) {

		const tileCount = tileCounts[ level ];
		const segmentLength = level === 0 ? blockCount : tileCounts[ level - 1 ];
		const inNode = level === 0 ? columnNode : scanPool[ level - 1 ];
		const outNode = level === 0 ? columnNode : scanPool[ level - 1 ];
		const totalsNode = scanPool[ level ];

		localScanKernels.push(
			buildPerBinLocalScanKernel( inNode, outNode, totalsNode, segmentLength, tileCount, level )
		);

		if ( level < scanLevels - 1 ) {

			addKernels.push(
				buildPerBinAddKernel( outNode, scanPool[ level ], segmentLength, tileCount, level )
			);

		}

	}

	const histogramKernels = [];
	const scatterKernels = [];

	for ( let round = 0; round < RADIX_ROUNDS; round ++ ) {

		const evenRound = round % 2 === 0;
		const srcKeyNode = evenRound ? key0Node : key1Node;
		const dstKeyNode = evenRound ? key1Node : key0Node;
		const srcIndexNode = evenRound ? orderNode : pingNode;
		const dstIndexNode = evenRound ? pingNode : orderNode;

		histogramKernels.push( buildHistogramKernel( srcKeyNode, round ) );
		scatterKernels.push( buildScatterKernel( srcKeyNode, srcIndexNode, dstKeyNode, dstIndexNode, round ) );

	}

	return {
		keyKernel,
		histogramKernels,
		transposeKernel,
		localScanKernels,
		addKernels,
		totalsReduceKernel,
		totalsScanKernel,
		scatterKernels,
		binCount: BIN_COUNT,
		radixRounds: RADIX_ROUNDS
	};

}

/**
 * Number of per-bin tiles at every hierarchical scan level. The last entry is
 * always one tile per bin.
 *
 * @private
 * @param {number} blockCount - The number of element blocks.
 * @param {number} workgroupSize - The scan tile width.
 * @return {Array<number>} The tile count per scan level.
 */
export function scanTileCounts( blockCount, workgroupSize ) {

	const counts = [];
	let tiles = Math.ceil( blockCount / workgroupSize );
	counts.push( tiles );

	while ( tiles > 1 ) {

		tiles = Math.ceil( tiles / workgroupSize );
		counts.push( tiles );

	}

	return counts;

}
