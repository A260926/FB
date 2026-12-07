/**
 * @description Loop Subdivision Surface
 * @about       Smooth subdivision surface modifier for use with three.js BufferGeometry.
 * @author      Stephens Nunnally <@stevinz>
 * @license     MIT - Copyright (c) 2022 Stephens Nunnally
 * @source      https://github.com/stevinz/three-subdivide
 */
/////////////////////////////////////////////////////////////////////////////////////
//
//  Functions
//      modify              Applies Loop subdivision to BufferGeometry, returns new BufferGeometry
//      edgeSplit           Splits all triangles at edges shared by coplanar triangles
//      flat                One iteration of Loop subdivision, without point averaging
//      smooth              One iteration of Loop subdivision, with point averaging
//
//  Info
//      This modifier uses the Loop (Charles Loop, 1987) subdivision surface algorithm to smooth
//      modern three.js BufferGeometry.
//
//      At one point, three.js included a subdivision surface modifier in the extended examples (see bottom
//      of file for links), it was removed in r125. The modifier was originally based on the Catmull-Clark
//      algorithm, which works best for geometry with convex coplanar n-gon faces. In three.js r60 the modifier
//      was changed to utilize the Loop algorithm. The Loop algorithm was designed to work better with triangle
//      based meshes.
//
//      The Loop algorithm, however, doesn't always provide uniform results as the vertices are
//      skewed toward the most used vertex positions. A triangle based box (e.g. BoxGeometry for example) will
//      tend to favor the corners. To alleviate this issue, this implementation includes an initial pass to split
//      coplanar faces at their shared edges. It starts by splitting along the longest shared edge first, and then
//      from that midpoint it splits to any remaining coplanar shared edges.
//
//      Also by default, this implementation inserts new uv coordinates, but does not average them using the Loop
//      algorithm. In some cases (often in flat geometries) this will produce undesired results, a
//      noticeable tearing will occur. In such cases, try passing 'uvSmooth' as true to enable uv averaging.
//
//  Note(s)
//      - This modifier returns a new BufferGeometry instance, it does not dispose() of the old geometry.
//
//      - This modifier returns a NonIndexed geometry. An Indexed geometry can be created by using the
//        BufferGeometryUtils.mergeVertices() function, see:
//        https://threejs.org/docs/?q=buffer#examples/en/utils/BufferGeometryUtils.mergeVertices
//
//      - This modifier works best with geometry whose triangles share edges AND edge vertices. See diagram below.
//
//          OKAY          NOT OKAY
//            O              O
//           /|\            / \
//          / | \          /   \
//         /  |  \        /     \
//        O---O---O      O---O---O
//         \  |  /        \  |  /
//          \ | /          \ | /
//           \|/            \|/
//            O              O
//
//  Reference(s)
//      - Subdivision Surfaces
//          https://www.microsoft.com/en-us/research/wp-content/uploads/2016/02/thesis-10.pdf
//          https://en.wikipedia.org/wiki/Loop_subdivision_surface
//          https://cseweb.ucsd.edu/~alchern/teaching/cse167_fa21/6-3Surfaces.pdf
//
//      - Original three.js SubdivisionModifier, r124 (Loop)
//          https://github.com/mrdoob/three.js/blob/r124/examples/jsm/modifiers/SubdivisionModifier.js
//
//      - Original three.js SubdivisionModifier, r59 (Catmull-Clark)
//          https://github.com/mrdoob/three.js/blob/r59/examples/js/modifiers/SubdivisionModifier.js
//
/////////////////////////////////////////////////////////////////////////////////////

import * as THREE from 'three';

///// Constants

const POSITION_DECIMALS = 2;

///// Local Variables

const _average = new THREE.Vector3();
const _center = new THREE.Vector3();
const _midpoint = new THREE.Vector3();
const _normal = new THREE.Vector3();
const _temp = new THREE.Vector3();

const _vector0 = new THREE.Vector3(); // .Vector4();
const _vector1 = new THREE.Vector3(); // .Vector4();
const _vector2 = new THREE.Vector3(); // .Vector4();
const _vec0to1 = new THREE.Vector3();
const _vec1to2 = new THREE.Vector3();
const _vec2to0 = new THREE.Vector3();

const _position = [
    new THREE.Vector3(),
    new THREE.Vector3(),
    new THREE.Vector3(),
];

const _vertex = [
    new THREE.Vector3(),
    new THREE.Vector3(),
    new THREE.Vector3(),
];

const _triangle = new THREE.Triangle();

/////////////////////////////////////////////////////////////////////////////////////
/////   Loop Subdivision Surface
/////////////////////////////////////////////////////////////////////////////////////

/** Loop subdivision surface modifier for use with modern three.js BufferGeometry */
export class LoopSubdivision {

    /////////////////////////////////////////////////////////////////////////////////////
    /////   Modify
    ////////////////////

    /**
     * Applies Loop subdivision modifier to geometry
     *
     * @param {Object} bufferGeometry - Three.js geometry to be subdivided
     * @param {Number} iterations - How many times to run subdividion
     * @param {Object} params - Optional parameters object, see below
     * @returns {Object} Returns new, subdivided, three.js BufferGeometry object
     *
     * Optional Parameters Object
     * @param {Boolean} split - Should coplanar faces be divided along shared edges before running Loop subdivision?
     * @param {Boolean} uvSmooth - Should UV values be averaged during subdivision?
     * @param {Boolean} preserveEdges - Should edges / breaks in geometry be ignored during subdivision?
     * @param {Boolean} flatOnly - If true, subdivision generates triangles, but does not modify positions
     * @param {Number} maxTriangles - If geometry contains more than this many triangles, subdivision will not continue
     * @param {Number} weight - How much to weigh favoring heavy corners vs favoring Loop's formula
     * @param {Boolean} topologyAware - If true, use geometry.userData.loopVertexIds to preserve the true control cage
     *        topology instead of matching vertices by hashed position (cannot be combined with uvSmooth)
     */
    static modify(bufferGeometry, iterations = 1, params = {}) {
        if (arguments.length > 3) console.warn(`LoopSubdivision.modify() now uses a parameter object. See readme for more info!`);

        if (typeof params !== 'object') params = {};

        ///// Parameters
        if (params.split === undefined) params.split = true;
        if (params.uvSmooth === undefined) params.uvSmooth = false;
        if (params.preserveEdges === undefined) params.preserveEdges = false;
        if (params.flatOnly === undefined) params.flatOnly = false;
        if (params.maxTriangles === undefined) params.maxTriangles = Infinity;
        if (params.weight === undefined) params.weight = 1;
        if (params.topologyAware === undefined) params.topologyAware = false;
        if (isNaN(params.weight) || !isFinite(params.weight)) params.weight = 1;
        params.weight = Math.max(0, (Math.min(1, params.weight)));

        if (params.topologyAware && params.uvSmooth) {
            throw new Error(`LoopSubdivision: 'topologyAware' cannot be combined with 'uvSmooth', UVs stay face linear`);
        }

        ///// Geometries
        // The topology path validates its own inputs and must never mutate the caller geometry
        // (verifyGeometry would call computeVertexNormals() on it when normals are missing).
        if (! params.topologyAware && ! verifyGeometry(bufferGeometry)) return bufferGeometry;
        let modifiedGeometry = bufferGeometry.clone();

        ///// Presplit
        // In topology aware mode a result fed back into modify() already carries the prepared
        // cage marker, so the coplanar presplit runs exactly once on the original control cage.
        const alreadyPrepared = params.topologyAware && modifiedGeometry.userData && modifiedGeometry.userData.loopTopologyPrepared === true;
        if (params.split && ! alreadyPrepared) {
            const splitGeometry = LoopSubdivision.edgeSplit(modifiedGeometry, params)
            modifiedGeometry.dispose();
            modifiedGeometry = splitGeometry;
        }

        ///// Apply Subdivision
        for (let i = 0; i < iterations; i++) {
            let currentTriangles = modifiedGeometry.attributes.position.count / 3;
            if (currentTriangles < params.maxTriangles) {
                let subdividedGeometry;

                // Subdivide
                if (params.flatOnly) {
                    subdividedGeometry = LoopSubdivision.flat(modifiedGeometry, params);
                } else {
                    subdividedGeometry = LoopSubdivision.smooth(modifiedGeometry, params);
                }

                // Copy and Resize Groups
                modifiedGeometry.groups.forEach((group) => {
                    subdividedGeometry.addGroup(group.start * 4, group.count * 4, group.materialIndex);
                });

                // Clean Up
                modifiedGeometry.dispose();
                modifiedGeometry = subdividedGeometry;
            }
        }

        ///// Return New Geometry
        return modifiedGeometry;
    }

    /////////////////////////////////////////////////////////////////////////////////////
    /////   Split Hypotenuse
    ////////////////////

    /**
     * Applies one iteration of split subdivision. Splits all triangles at edges shared by coplanar triangles.
     * Starts by splitting at longest shared edge, followed by splitting from that new center edge point to the
     * center of any other shared edges.
     */
    static edgeSplit(geometry, params = {}) {

        ///// Topology Aware Path: shared edges are identified by control vertex identity, not position.
        ///// Runs before verifyGeometry so a missing normal is only computed on the internal clone.
        if (params && params.topologyAware) {
            return topologyEdgeSplit(geometry, params);
        }

        ///// Geometries
        if (! verifyGeometry(geometry)) return geometry;

        const existing = (geometry.index !== null) ? geometry.toNonIndexed() : geometry.clone();
        const split = new THREE.BufferGeometry();

        ///// Attributes
        const attributeList = gatherAttributes(existing);
        const vertexCount = existing.attributes.position.count;
        const posAttribute = existing.getAttribute('position');
        const norAttribute = existing.getAttribute('normal');
        const edgeHashToTriangle = {};
        const triangleEdgeHashes = [];
        const edgeLength = {};
        const triangleExist = [];

        ///// Edges
        for (let i = 0; i < vertexCount; i += 3) {

            // Positions
            _vector0.fromBufferAttribute(posAttribute, i + 0);
            _vector1.fromBufferAttribute(posAttribute, i + 1);
            _vector2.fromBufferAttribute(posAttribute, i + 2);
            _normal.fromBufferAttribute(norAttribute, i);
            const vecHash0 = hashFromVector(_vector0);
            const vecHash1 = hashFromVector(_vector1);
            const vecHash2 = hashFromVector(_vector2);

            // Verify Area
            const triangleSize = _triangle.set(_vector0, _vector1, _vector2).getArea();
            triangleExist.push(! fuzzy(triangleSize, 0));
            if (! triangleExist[i / 3]) {
                triangleEdgeHashes.push([]);
                continue;
            }

            // Calculate Normals
            calcNormal(_normal, _vector0, _vector1, _vector2);
            const normalHash = hashFromVector(_normal);

            // Vertex Hashes
            const hashes = [
                `${vecHash0}_${vecHash1}_${normalHash}`, // [0]: 0to1
                `${vecHash1}_${vecHash0}_${normalHash}`, // [1]: 1to0
                `${vecHash1}_${vecHash2}_${normalHash}`, // [2]: 1to2
                `${vecHash2}_${vecHash1}_${normalHash}`, // [3]: 2to1
                `${vecHash2}_${vecHash0}_${normalHash}`, // [4]: 2to0
                `${vecHash0}_${vecHash2}_${normalHash}`, // [5]: 0to2
            ];

            // Store Edge Hashes
            const index = i / 3;
            for (let j = 0; j < hashes.length; j++) {
                // Attach Triangle Index to Edge Hash
                if (! edgeHashToTriangle[hashes[j]]) edgeHashToTriangle[hashes[j]] = [];
                edgeHashToTriangle[hashes[j]].push(index);

                // Edge Length
                if (! edgeLength[hashes[j]]) {
                    if (j === 0 || j === 1) edgeLength[hashes[j]] = _vector0.distanceTo(_vector1);
                    if (j === 2 || j === 3) edgeLength[hashes[j]] = _vector1.distanceTo(_vector2);
                    if (j === 4 || j === 5) edgeLength[hashes[j]] = _vector2.distanceTo(_vector0);
                }
            }

            // Triangle Edge Reference
            triangleEdgeHashes.push([ hashes[0], hashes[2], hashes[4] ]);
        }

        ///// Build Geometry, Set Attributes
        attributeList.forEach((attributeName) => {
            const attribute = existing.getAttribute(attributeName);
            if (! attribute) return;
            const floatArray = splitAttribute(attribute, attributeName);
            split.setAttribute(attributeName, new THREE.BufferAttribute(floatArray, attribute.itemSize));
        });

        ///// Morph Attributes
        const morphAttributes = existing.morphAttributes;
        for (const attributeName in morphAttributes) {
            const array = [];
            const morphAttribute = morphAttributes[attributeName];

            // Process Array of Float32BufferAttributes
            for (let i = 0, l = morphAttribute.length; i < l; i++) {
                if (morphAttribute[i].count !== vertexCount) continue;
                const floatArray = splitAttribute(morphAttribute[i], attributeName, true);
                array.push(new THREE.BufferAttribute(floatArray, morphAttribute[i].itemSize));
            }
            split.morphAttributes[attributeName] = array;
        }
        split.morphTargetsRelative = existing.morphTargetsRelative;

        // Clean Up, Return New Geometry
        existing.dispose();
        return split;

        // Loop Subdivide Function
        function splitAttribute(attribute, attributeName, morph = false) {
            const newTriangles = 4; /* maximum number of new triangles */
            const arrayLength = (vertexCount * attribute.itemSize) * newTriangles;
            const floatArray = new attribute.array.constructor(arrayLength);

            const processGroups = (attributeName === 'position' && ! morph && existing.groups.length > 0);
            let groupStart = undefined, groupMaterial = undefined;

            let index = 0;
            let skipped = 0;
            let step = attribute.itemSize;
            for (let i = 0; i < vertexCount; i += 3) {

                // Verify Triangle is Valid
                if (! triangleExist[i / 3]) {
                    skipped += 3;
                    continue;
                }

                // Get Triangle Points
                _vector0.fromBufferAttribute(attribute, i + 0);
                _vector1.fromBufferAttribute(attribute, i + 1);
                _vector2.fromBufferAttribute(attribute, i + 2);

                // Check for Shared Edges
                const existingIndex = i / 3;
                const edgeHash0to1 = triangleEdgeHashes[existingIndex][0];
                const edgeHash1to2 = triangleEdgeHashes[existingIndex][1];
                const edgeHash2to0 = triangleEdgeHashes[existingIndex][2];

                const edgeCount0to1 = edgeHashToTriangle[edgeHash0to1].length;
                const edgeCount1to2 = edgeHashToTriangle[edgeHash1to2].length;
                const edgeCount2to0 = edgeHashToTriangle[edgeHash2to0].length;
                const sharedCount = (edgeCount0to1 + edgeCount1to2 + edgeCount2to0) - 3;

                // New Index (Before New Triangles, used for Groups)
                const loopStartIndex = ((index * 3) / step) / 3;

                // No Shared Edges
                if (sharedCount === 0) {
                    setTriangle(floatArray, index, step, _vector0, _vector1, _vector2); index += (step * 3);

                // Shared Edges
                } else {
                    const length0to1 = edgeLength[edgeHash0to1];
                    const length1to2 = edgeLength[edgeHash1to2];
                    const length2to0 = edgeLength[edgeHash2to0];

                    // Add New Triangle Positions
                    if ((length0to1 > length1to2 || edgeCount1to2 <= 1) &&
                        (length0to1 > length2to0 || edgeCount2to0 <= 1) && edgeCount0to1 > 1) {
                        _center.copy(_vector0).add(_vector1).divideScalar(2.0);
                        if (edgeCount2to0 > 1) {
                            _midpoint.copy(_vector2).add(_vector0).divideScalar(2.0);
                            setTriangle(floatArray, index, step, _vector0, _center, _midpoint); index += (step * 3);
                            setTriangle(floatArray, index, step, _center, _vector2, _midpoint); index += (step * 3);
                        } else {
                            setTriangle(floatArray, index, step, _vector0, _center, _vector2); index += (step * 3);
                        }
                        if (edgeCount1to2 > 1) {
                            _midpoint.copy(_vector1).add(_vector2).divideScalar(2.0);
                            setTriangle(floatArray, index, step, _center, _vector1, _midpoint); index += (step * 3);
                            setTriangle(floatArray, index, step, _midpoint, _vector2, _center); index += (step * 3);
                        } else {
                            setTriangle(floatArray, index, step, _vector1, _vector2, _center); index += (step * 3);
                        }

                    } else if ((length1to2 > length2to0 || edgeCount2to0 <= 1) && edgeCount1to2 > 1) {
                        _center.copy(_vector1).add(_vector2).divideScalar(2.0);
                        if (edgeCount0to1 > 1) {
                            _midpoint.copy(_vector0).add(_vector1).divideScalar(2.0);
                            setTriangle(floatArray, index, step, _center, _midpoint, _vector1); index += (step * 3);
                            setTriangle(floatArray, index, step, _midpoint, _center, _vector0); index += (step * 3);
                        } else {
                            setTriangle(floatArray, index, step, _vector1, _center, _vector0); index += (step * 3);
                        }
                        if (edgeCount2to0 > 1) {
                            _midpoint.copy(_vector2).add(_vector0).divideScalar(2.0);
                            setTriangle(floatArray, index, step, _center, _vector2, _midpoint); index += (step * 3);
                            setTriangle(floatArray, index, step, _midpoint, _vector0, _center); index += (step * 3);
                        } else {
                            setTriangle(floatArray, index, step, _vector2, _vector0, _center); index += (step * 3);
                        }

                    } else if (edgeCount2to0 > 1) {
                        _center.copy(_vector2).add(_vector0).divideScalar(2.0);
                        if (edgeCount1to2 > 1) {
                            _midpoint.copy(_vector1).add(_vector2).divideScalar(2.0);
                            setTriangle(floatArray, index, step, _vector2, _center, _midpoint); index += (step * 3);
                            setTriangle(floatArray, index, step, _center, _vector1, _midpoint); index += (step * 3);
                        } else {
                            setTriangle(floatArray, index, step, _vector2, _center, _vector1); index += (step * 3);
                        }
                        if (edgeCount0to1 > 1) {
                            _midpoint.copy(_vector0).add(_vector1).divideScalar(2.0);
                            setTriangle(floatArray, index, step, _vector0, _midpoint, _center); index += (step * 3);
                            setTriangle(floatArray, index, step, _midpoint, _vector1, _center); index += (step * 3);
                        } else {
                            setTriangle(floatArray, index, step, _vector0, _vector1, _center); index += (step * 3);
                        }

                    } else {
                        setTriangle(floatArray, index, step, _vector0, _vector1, _vector2); index += (step * 3);
                    }
                }

                // Process Groups
                if (processGroups) {
                    existing.groups.forEach((group) => {
                        if (group.start === (i - skipped)) {
                            if (groupStart !== undefined && groupMaterial !== undefined) {
                                split.addGroup(groupStart, loopStartIndex - groupStart, groupMaterial);
                            }
                            groupStart = loopStartIndex;
                            groupMaterial = group.materialIndex;
                        }
                    });
                }

                // Reset Skipped Triangle Counter
                skipped = 0;
            }

            // Resize Array
            const reducedCount = (index * 3) / step;
            const reducedArray = new attribute.array.constructor(reducedCount);
            for (let i = 0; i < reducedCount; i++) {
                reducedArray[i] = floatArray[i];
            }

            // Final Group
            if (processGroups && groupStart !== undefined && groupMaterial !== undefined) {
                split.addGroup(groupStart, (((index * 3) / step) / 3) - groupStart, groupMaterial);
            }

            return reducedArray;
        }
    }

    /////////////////////////////////////////////////////////////////////////////////////
    /////   Flat
    ////////////////////

    /** Applies one iteration of Loop (flat) subdivision (1 triangle split into 4 triangles) */
    static flat(geometry, params = {}) {

        ///// Topology Aware Path: identity is carried onto the subdivided corners.
        ///// Runs before verifyGeometry so a missing normal is only computed on the internal clone.
        if (params && params.topologyAware) {
            return topologyFlat(geometry, params);
        }

        ///// Geometries
        if (! verifyGeometry(geometry)) return geometry;

        const existing = (geometry.index !== null) ? geometry.toNonIndexed() : geometry.clone();
        const loop = new THREE.BufferGeometry();

        ///// Attributes
        const attributeList = gatherAttributes(existing);
        const vertexCount = existing.attributes.position.count;

        ///// Build Geometry
        attributeList.forEach((attributeName) => {
            const attribute = existing.getAttribute(attributeName);
            if (! attribute) return;

            loop.setAttribute(attributeName, LoopSubdivision.flatAttribute(attribute, vertexCount, params));
        });

        ///// Morph Attributes
        const morphAttributes = existing.morphAttributes;
        for (const attributeName in morphAttributes) {
            const array = [];
            const morphAttribute = morphAttributes[attributeName];

            // Process Array of Float32BufferAttributes
			for (let i = 0, l = morphAttribute.length; i < l; i++) {
                if (morphAttribute[i].count !== vertexCount) continue;
                array.push(LoopSubdivision.flatAttribute(morphAttribute[i], vertexCount, params));
            }
            loop.morphAttributes[attributeName] = array;
        }
        loop.morphTargetsRelative = existing.morphTargetsRelative;

        ///// Clean Up
        existing.dispose();
        return loop;
    }

    static flatAttribute(attribute, vertexCount, params = {}) {
        const newTriangles = 4;
        const arrayLength = (vertexCount * attribute.itemSize) * newTriangles;
        const floatArray = new attribute.array.constructor(arrayLength);

        let index = 0;
        let step = attribute.itemSize;
        for (let i = 0; i < vertexCount; i += 3) {

            // Original Vertices
            _vector0.fromBufferAttribute(attribute, i + 0);
            _vector1.fromBufferAttribute(attribute, i + 1);
            _vector2.fromBufferAttribute(attribute, i + 2);

            // Midpoints
            _vec0to1.copy(_vector0).add(_vector1).divideScalar(2.0);
            _vec1to2.copy(_vector1).add(_vector2).divideScalar(2.0);
            _vec2to0.copy(_vector2).add(_vector0).divideScalar(2.0);

            // Add New Triangle Positions
            setTriangle(floatArray, index, step, _vector0, _vec0to1, _vec2to0); index += (step * 3);
            setTriangle(floatArray, index, step, _vector1, _vec1to2, _vec0to1); index += (step * 3);
            setTriangle(floatArray, index, step, _vector2, _vec2to0, _vec1to2); index += (step * 3);
            setTriangle(floatArray, index, step, _vec0to1, _vec1to2, _vec2to0); index += (step * 3);
        }

        return new THREE.BufferAttribute(floatArray, attribute.itemSize);
    }

    /////////////////////////////////////////////////////////////////////////////////////
    /////   Smooth
    ////////////////////

    /** Applies one iteration of Loop (smooth) subdivision (1 triangle split into 4 triangles) */
    static smooth(geometry, params = {}) {

        if (typeof params !== 'object') params = {};

        ///// Parameters
        if (params.uvSmooth === undefined) params.uvSmooth = false;
        if (params.preserveEdges === undefined) params.preserveEdges = false;
        if (params.topologyAware === undefined) params.topologyAware = false;

        if (params.topologyAware && params.uvSmooth) {
            throw new Error(`LoopSubdivision: 'topologyAware' cannot be combined with 'uvSmooth', UVs stay face linear`);
        }

        ///// Topology Aware Path: adjacency comes from control vertex identity, not hashed positions.
        ///// Runs before verifyGeometry so a missing normal is only computed on the internal clone.
        if (params.topologyAware) {
            return topologySmooth(geometry, params);
        }

        ///// Geometries
        if (! verifyGeometry(geometry)) return geometry;

        const existing = (geometry.index !== null) ? geometry.toNonIndexed() : geometry.clone();
        const flat = LoopSubdivision.flat(existing, params);
        const loop = new THREE.BufferGeometry();

        ///// Attributes
        const attributeList = gatherAttributes(existing);
        const vertexCount = existing.attributes.position.count;
        const posAttribute = existing.getAttribute('position');
        const flatPosition = flat.getAttribute('position');
        const hashToIndex = {};             // Position hash mapped to index values of same position
        const existingNeighbors = {};       // Position hash mapped to existing vertex neighbors
        const flatOpposites = {};           // Position hash mapped to new edge point opposites
        const existingEdges = {};

        function addNeighbor(posHash, neighborHash, index) {
            if (! existingNeighbors[posHash]) existingNeighbors[posHash] = {};
            if (! existingNeighbors[posHash][neighborHash]) existingNeighbors[posHash][neighborHash] = [];
            existingNeighbors[posHash][neighborHash].push(index);
        }

        function addOpposite(posHash, index) {
            if (! flatOpposites[posHash]) flatOpposites[posHash] = [];
            flatOpposites[posHash].push(index);
        }

        function addEdgePoint(posHash, edgeHash) {
            if (! existingEdges[posHash]) existingEdges[posHash] = new Set();
            existingEdges[posHash].add(edgeHash);
        }

        ///// Existing Vertex Hashes
        for (let i = 0; i < vertexCount; i += 3) {
            const posHash0 = hashFromVector(_vertex[0].fromBufferAttribute(posAttribute, i + 0));
            const posHash1 = hashFromVector(_vertex[1].fromBufferAttribute(posAttribute, i + 1));
            const posHash2 = hashFromVector(_vertex[2].fromBufferAttribute(posAttribute, i + 2));

            // Neighbors (of Existing Geometry)
            addNeighbor(posHash0, posHash1, i + 1);
            addNeighbor(posHash0, posHash2, i + 2);
            addNeighbor(posHash1, posHash0, i + 0);
            addNeighbor(posHash1, posHash2, i + 2);
            addNeighbor(posHash2, posHash0, i + 0);
            addNeighbor(posHash2, posHash1, i + 1);

            // Opposites (of new FlatSubdivided vertices)
            _vec0to1.copy(_vertex[0]).add(_vertex[1]).divideScalar(2.0);
            _vec1to2.copy(_vertex[1]).add(_vertex[2]).divideScalar(2.0);
            _vec2to0.copy(_vertex[2]).add(_vertex[0]).divideScalar(2.0);
            const hash0to1 = hashFromVector(_vec0to1);
            const hash1to2 = hashFromVector(_vec1to2);
            const hash2to0 = hashFromVector(_vec2to0);
            addOpposite(hash0to1, i + 2);
            addOpposite(hash1to2, i + 0);
            addOpposite(hash2to0, i + 1);

            // Track Edges for 'edgePreserve'
            addEdgePoint(posHash0, hash0to1);
            addEdgePoint(posHash0, hash2to0);
            addEdgePoint(posHash1, hash0to1);
            addEdgePoint(posHash1, hash1to2);
            addEdgePoint(posHash2, hash1to2);
            addEdgePoint(posHash2, hash2to0);
        }

        ///// Flat Position to Index Map
        for (let i = 0; i < flat.attributes.position.count; i++) {
            const posHash = hashFromVector(_temp.fromBufferAttribute(flatPosition, i));
            if (! hashToIndex[posHash]) hashToIndex[posHash] = [];
            hashToIndex[posHash].push(i);
        }

        ///// Build Geometry, Set Attributes
        attributeList.forEach((attributeName) => {
            const existingAttribute = existing.getAttribute(attributeName);
            const flattenedAttribute = flat.getAttribute(attributeName);
            if (existingAttribute === undefined || flattenedAttribute === undefined) return;

            const floatArray = subdivideAttribute(attributeName, existingAttribute, flattenedAttribute);
            loop.setAttribute(attributeName, new THREE.BufferAttribute(floatArray, flattenedAttribute.itemSize));
        });

        ///// Morph Attributes
        const morphAttributes = existing.morphAttributes;
        for (const attributeName in morphAttributes) {
            const array = [];
            const morphAttribute = morphAttributes[attributeName];

            // Process Array of Float32BufferAttributes
            for (let i = 0, l = morphAttribute.length; i < l; i++) {
                if (morphAttribute[i].count !== vertexCount) continue;
                const existingAttribute = morphAttribute[i];
                const flattenedAttribute = LoopSubdivision.flatAttribute(morphAttribute[i], morphAttribute[i].count, params)

                const floatArray = subdivideAttribute(attributeName, existingAttribute, flattenedAttribute);
                array.push(new THREE.BufferAttribute(floatArray, flattenedAttribute.itemSize));
            }
            loop.morphAttributes[attributeName] = array;
        }
        loop.morphTargetsRelative = existing.morphTargetsRelative;

        ///// Clean Up
        flat.dispose();
        existing.dispose();
        return loop;

        //////////

        // Loop Subdivide Function
        function subdivideAttribute(attributeName, existingAttribute, flattenedAttribute) {
            const arrayLength = (flat.attributes.position.count * flattenedAttribute.itemSize);
            const floatArray = new existingAttribute.array.constructor(arrayLength);

            // Process Triangles
            let index = 0;
            for (let i = 0; i < flat.attributes.position.count; i += 3) {

                // Process Triangle Points
                for (let v = 0; v < 3; v++) {

                    if (attributeName === 'uv' && ! params.uvSmooth) {

                        _vertex[v].fromBufferAttribute(flattenedAttribute, i + v);

                    } else if (attributeName === 'normal') { // && params.normalSmooth) {

                        _position[v].fromBufferAttribute(flatPosition, i + v);
                        const positionHash = hashFromVector(_position[v]);
                        const positions = hashToIndex[positionHash];

                        const k = Object.keys(positions).length;
                        const beta = 0.75 / k;
                        const startWeight = 1.0 - (beta * k);

                        _vertex[v].fromBufferAttribute(flattenedAttribute, i + v);
                        _vertex[v].multiplyScalar(startWeight);

                        positions.forEach(positionIndex => {
                            _average.fromBufferAttribute(flattenedAttribute, positionIndex);
                            _average.multiplyScalar(beta);
                            _vertex[v].add(_average);
                        });


                    } else { // 'position', 'color', etc...

                        _vertex[v].fromBufferAttribute(flattenedAttribute, i + v);
                        _position[v].fromBufferAttribute(flatPosition, i + v);

                        const positionHash = hashFromVector(_position[v]);
                        const neighbors = existingNeighbors[positionHash];
                        const opposites = flatOpposites[positionHash];

                        ///// Adjust Source Vertex
                        if (neighbors) {

                            // Check Edges have even Opposite Points
                            if (params.preserveEdges) {
                                const edgeSet = existingEdges[positionHash];
                                let hasPair = true;
                                for (const edgeHash of edgeSet) {
                                    if (flatOpposites[edgeHash].length % 2 !== 0) hasPair = false;
                                }
                                if (! hasPair) continue;
                            }

                            // Number of Neighbors
                            const k = Object.keys(neighbors).length;

                            ///// Loop's Formula
                            const beta = 1 / k * ((5/8) - Math.pow((3/8) + (1/4) * Math.cos(2 * Math.PI / k), 2));

                            ///// Warren's Formula
                            // const beta = (k > 3) ? 3 / (8 * k) : ((k === 3) ? 3 / 16 : 0);

                            ///// Stevinz' Formula
                            // const beta = 0.5 / k;

                            ///// Corners
                            const heavy = (1 / k) / k;

                            ///// Interpolate Beta -> Heavy
                            const weight = lerp(heavy, beta, params.weight);

                            ///// Average with Neighbors
                            const startWeight = 1.0 - (weight * k);
                            _vertex[v].multiplyScalar(startWeight);

                            for (let neighborHash in neighbors) {
                                const neighborIndices = neighbors[neighborHash];

                                _average.set(0, 0, 0);
                                for (let j = 0; j < neighborIndices.length; j++) {
                                    _average.add(_temp.fromBufferAttribute(existingAttribute, neighborIndices[j]));
                                }
                                _average.divideScalar(neighborIndices.length);

                                _average.multiplyScalar(weight);
                                _vertex[v].add(_average);
                            }

                        ///// Newly Added Edge Vertex
                        } else if (opposites && opposites.length === 2) {
                            const k = opposites.length;
                            const beta = 0.125; /* 1/8 */
                            const startWeight = 1.0 - (beta * k);
                            _vertex[v].multiplyScalar(startWeight);

                            opposites.forEach(oppositeIndex => {
                                _average.fromBufferAttribute(existingAttribute, oppositeIndex);
                                _average.multiplyScalar(beta);
                                _vertex[v].add(_average);
                            });
                        }
                    }
                }

                // Add New Triangle Position
                setTriangle(floatArray, index, flattenedAttribute.itemSize, _vertex[0], _vertex[1], _vertex[2]);
                index += (flattenedAttribute.itemSize * 3);
            }

            return floatArray;
        }

    }

}

/////////////////////////////////////////////////////////////////////////////////////
/////   Local Functions, Topology Aware Subdivision
/////////////////////////////////////////////////////////////////////////////////////

/**
 * Topology aware subdivision keeps control cage connectivity through explicit vertex identities
 * stored at geometry.userData.loopVertexIds. Every position entry (every triangle corner in the
 * non-indexed representation) carries a non-negative safe integer id: corners split by UV seams
 * share an id, coincident corners of separate components use different ids.
 */

/**
 * Converts the incoming geometry to a non-indexed clone and resolves / validates one identity id
 * per triangle corner. Throws before any result geometry is produced on invalid identity data.
 */
function topologyPrepare(geometry) {
    if (geometry === undefined || ! geometry || ! geometry.isBufferGeometry) {
        throw new Error(`LoopSubdivision: topology aware subdivision requires a BufferGeometry`);
    }
    if (geometry.attributes.position === undefined) {
        throw new Error(`LoopSubdivision: Geometry provided missing required 'position' attribute`);
    }

    const indexed = geometry.index !== null;
    let existing;
    let ids;

    if (indexed) {
        // Indexed input without explicit ids: the original vertex index is the control identity.
        existing = geometry.toNonIndexed();
        const indexArray = geometry.index.array;
        const provided = geometry.userData ? geometry.userData.loopVertexIds : undefined;
        ids = new Array(indexArray.length);
        if (provided !== undefined && provided !== null) {
            if (provided.length !== geometry.attributes.position.count) {
                throw new Error(`LoopSubdivision: loopVertexIds length (${provided.length}) must match indexed position count (${geometry.attributes.position.count})`);
            }
            for (let i = 0; i < indexArray.length; i++) ids[i] = provided[indexArray[i]];
        } else {
            for (let i = 0; i < indexArray.length; i++) ids[i] = indexArray[i];
        }
    } else {
        const provided = geometry.userData ? geometry.userData.loopVertexIds : undefined;
        if (provided === undefined || provided === null) {
            throw new Error(`LoopSubdivision: topology aware subdivision requires 'geometry.userData.loopVertexIds' for non-indexed geometry`);
        }
        existing = geometry.clone();
        ids = Array.from(provided);
    }

    // Never mutate the caller's geometry: missing normals are computed on the working copy.
    if (existing.attributes.normal === undefined) existing.computeVertexNormals();

    const positionCount = existing.attributes.position.count;
    if (ids.length !== positionCount) {
        throw new Error(`LoopSubdivision: loopVertexIds length (${ids.length}) must match position entry count (${positionCount})`);
    }
    for (let i = 0; i < ids.length; i++) {
        if (! Number.isSafeInteger(ids[i]) || ids[i] < 0) {
            throw new Error(`LoopSubdivision: loopVertexIds[${i}] must be a non-negative safe integer`);
        }
    }

    // Positions must be finite and consistent within an identity.
    const positionAttribute = existing.attributes.position;
    const positionArray = positionAttribute.array;
    const positionStep = positionAttribute.itemSize;
    const identityPosition = new Map();
    for (let c = 0; c < positionCount; c++) {
        const id = ids[c];
        const offset = c * positionStep;
        const reference = identityPosition.get(id);
        if (reference === undefined) {
            const values = [];
            for (let j = 0; j < positionStep; j++) {
                const value = positionArray[offset + j];
                if (! Number.isFinite(value)) {
                    throw new Error(`LoopSubdivision: position at corner ${c} contains a non-finite value`);
                }
                values.push(value);
            }
            identityPosition.set(id, values);
        } else {
            for (let j = 0; j < positionStep; j++) {
                if (positionArray[offset + j] !== reference[j]) {
                    throw new Error(`LoopSubdivision: corners sharing loopVertexId ${id} have inconsistent positions`);
                }
            }
        }
    }

    // Absolute and relative position morph targets must use the same identity consistency.
    const morphPosition = existing.morphAttributes.position;
    if (morphPosition) {
        for (let m = 0; m < morphPosition.length; m++) {
            const morphAttribute = morphPosition[m];
            if (morphAttribute.count !== positionCount) continue;
            const morphArray = morphAttribute.array;
            const morphStep = morphAttribute.itemSize;
            const identityMorph = new Map();
            for (let c = 0; c < positionCount; c++) {
                const id = ids[c];
                const offset = c * morphStep;
                const reference = identityMorph.get(id);
                if (reference === undefined) {
                    const values = [];
                    for (let j = 0; j < morphStep; j++) values.push(morphArray[offset + j]);
                    identityMorph.set(id, values);
                } else {
                    for (let j = 0; j < morphStep; j++) {
                        if (morphArray[offset + j] !== reference[j]) {
                            throw new Error(`LoopSubdivision: corners sharing loopVertexId ${id} have inconsistent position morph values`);
                        }
                    }
                }
            }
        }
    }

    return { existing, ids };
}

/**
 * Builds identity based edge connectivity. An edge is shared only when two faces use the same
 * unordered pair of identities. Coincident positions belonging to different identities never
 * connect, so touching components stay separate.
 */
function topologyBuild(ids, positions) {
    const faceCount = ids.length / 3;
    const edgeMap = new Map();
    const faceEdges = new Array(faceCount);

    for (let f = 0; f < faceCount; f++) {
        const c0 = f * 3;
        const c1 = c0 + 1;
        const c2 = c0 + 2;
        const id0 = ids[c0];
        const id1 = ids[c1];
        const id2 = ids[c2];

        if (id0 === id1 || id1 === id2 || id2 === id0) {
            throw new Error(`LoopSubdivision: face ${f} is degenerate, its three loopVertexIds must differ`);
        }
        if (positions) {
            _vector0.fromBufferAttribute(positions, c0);
            _vector1.fromBufferAttribute(positions, c1);
            _vector2.fromBufferAttribute(positions, c2);
            const area = _triangle.set(_vector0, _vector1, _vector2).getArea();
            if (fuzzy(area, 0)) {
                throw new Error(`LoopSubdivision: face ${f} is degenerate (zero area)`);
            }
        }

        const directed = [ [id0, id1, c0, c1], [id1, id2, c1, c2], [id2, id0, c2, c0] ];
        const edges = [];
        for (const [a, b, ca, cb] of directed) {
            const key = (a < b) ? `${a}|${b}` : `${b}|${a}`;
            let record = edgeMap.get(key);
            if (record === undefined) {
                record = { key, lo: Math.min(a, b), hi: Math.max(a, b), faces: [] };
                edgeMap.set(key, record);
            }
            if (record.faces.length === 2) {
                throw new Error(`LoopSubdivision: edge (${record.lo}, ${record.hi}) touches more than two faces, geometry is not a 2-manifold`);
            }
            if (record.faces.length === 1 && record.faces[0].a === a && record.faces[0].b === b) {
                throw new Error(`LoopSubdivision: shared edge (${record.lo}, ${record.hi}) has inconsistent face orientation`);
            }
            record.faces.push({ face: f, a, b, ca, cb });
            edges.push(record);
        }
        faceEdges[f] = edges;
    }

    return { faceCount, edgeMap, faceEdges };
}

/** Allocates fresh edge point identities above every existing identity. */
function topologyEdgeIdAllocator(ids) {
    let nextId = 0;
    for (let i = 0; i < ids.length; i++) if (ids[i] > nextId) nextId = ids[i];
    const edgeIdByKey = new Map();
    return function edgeId(record) {
        let id = edgeIdByKey.get(record.key);
        if (id === undefined) {
            id = ++nextId;
            edgeIdByKey.set(record.key, id);
        }
        return id;
    };
}

/**
 * Materializes an output BufferGeometry from a list of per-face sub triangles. Each corner spec
 * is { id, refs: [[inputCorner, weight], ...], lin: [[inputCorner, weight], ...] }:
 * 'refs' drives every smoothed attribute, 'lin' keeps an attribute face linear (uvSmooth = false).
 * When 'normalLinear' is true (smooth pass), normals are first interpolated linearly and then
 * blended within each identity by topologySmoothNormals(), matching the hash based normal rule.
 */
function topologyEmit(existing, triangles, ids, idsOut, groupsOut, normalLinear = false) {
    const loop = new THREE.BufferGeometry();
    const cornerCount = triangles.length * 3;

    const writeAttribute = (source, isUv, isLinearNormal) => {
        const step = source.itemSize;
        const floatArray = new source.array.constructor(cornerCount * step);
        let write = 0;
        for (const triangle of triangles) {
            for (const spec of triangle) {
                const refs = (isUv || isLinearNormal) ? spec.lin : spec.refs;
                for (let j = 0; j < step; j++) {
                    let value = 0;
                    for (const [corner, weight] of refs) {
                        value += source.array[corner * step + j] * weight;
                    }
                    floatArray[write++] = value;
                }
            }
        }
        return new THREE.BufferAttribute(floatArray, step);
    };

    gatherAttributes(existing).forEach((attributeName) => {
        const source = existing.getAttribute(attributeName);
        if (! source) return;
        loop.setAttribute(attributeName, writeAttribute(source, attributeName === 'uv', normalLinear && attributeName === 'normal'));
    });

    // Morph attributes reuse the exact same geometric weights as the base cage positions.
    const morphAttributes = existing.morphAttributes;
    for (const attributeName in morphAttributes) {
        const array = [];
        for (const source of morphAttributes[attributeName]) {
            if (source.count !== existing.attributes.position.count) continue;
            array.push(writeAttribute(source, attributeName === 'uv', normalLinear && attributeName === 'normal'));
        }
        loop.morphAttributes[attributeName] = array;
    }
    loop.morphTargetsRelative = existing.morphTargetsRelative;

    if (groupsOut) groupsOut.forEach((group) => loop.addGroup(group.start, group.count, group.materialIndex));
    loop.userData.loopVertexIds = Array.from(idsOut);
    // Internal marker: the coplanar presplit / first subdivision has already run on this cage,
    // so modify() must not presplit again when a previous result is fed back in.
    loop.userData.loopTopologyPrepared = true;
    return loop;
}

/**
 * Re-evaluates normals the way the hash based path did: after face linear interpolation, every
 * corner sharing one identity is blended with its identity mean (beta = 0.75 / k). Applied to
 * the base normal and any normal morph targets so no averaging crosses a topology boundary.
 */
function topologySmoothNormals(loop, idsOut) {
    const blendAttribute = (normalAttribute) => {
        if (! normalAttribute) return;

        const groups = new Map();
        for (let c = 0; c < idsOut.length; c++) {
            const id = idsOut[c];
            if (! groups.has(id)) groups.set(id, []);
            groups.get(id).push(c);
        }

        const step = normalAttribute.itemSize;
        const array = normalAttribute.array;
        for (const corners of groups.values()) {
            const k = corners.length;
            const beta = 0.75 / k;
            const startWeight = 1.0 - (beta * k);
            const means = [];
            for (let j = 0; j < step; j++) {
                let sum = 0;
                for (const corner of corners) sum += array[corner * step + j];
                means.push(sum / k);
            }
            for (const corner of corners) {
                for (let j = 0; j < step; j++) {
                    const own = array[corner * step + j];
                    array[corner * step + j] = (own * startWeight) + (means[j] * beta * k);
                }
            }
        }
    };

    blendAttribute(loop.getAttribute('normal'));
    if (loop.morphAttributes.normal) {
        for (const morphNormal of loop.morphAttributes.normal) blendAttribute(morphNormal);
    }
}

/** Topology aware version of LoopSubdivision.flat(): one triangle becomes four, ids travel along. */
function topologyFlat(geometry, params = {}) {
    const { existing, ids } = topologyPrepare(geometry);
    const { faceCount, faceEdges } = topologyBuild(ids);
    const allocateEdgeId = topologyEdgeIdAllocator(ids);

    const triangles = [];
    const idsOut = [];
    const oldSpec = (corner) => ({ id: ids[corner], refs: [[corner, 1]], lin: [[corner, 1]] });
    const midSpec = (face, edgeIndex) => {
        const record = faceEdges[face][edgeIndex];
        const incidence = record.faces[0].face === face ? record.faces[0] : record.faces[1];
        const refs = [ [incidence.ca, 0.5], [incidence.cb, 0.5] ];
        return { id: allocateEdgeId(record), refs, lin: refs };
    };

    for (let f = 0; f < faceCount; f++) {
        const c0 = f * 3;
        const c1 = c0 + 1;
        const c2 = c0 + 2;
        const o0 = oldSpec(c0);
        const o1 = oldSpec(c1);
        const o2 = oldSpec(c2);
        const m01 = midSpec(f, 0);
        const m12 = midSpec(f, 1);
        const m20 = midSpec(f, 2);

        triangles.push([o0, m01, m20]);
        triangles.push([o1, m12, m01]);
        triangles.push([o2, m20, m12]);
        triangles.push([m01, m12, m20]);
    }

    for (const triangle of triangles) for (const spec of triangle) idsOut.push(spec.id);
    return topologyEmit(existing, triangles, ids, idsOut, null);
}

/** Topology aware version of LoopSubdivision.smooth(), adjacency is derived from identities. */
function topologySmooth(geometry, params = {}) {
    const { existing, ids } = topologyPrepare(geometry);
    const positions = existing.getAttribute('position');
    const { faceCount, faceEdges, edgeMap } = topologyBuild(ids, positions);
    const allocateEdgeId = topologyEdgeIdAllocator(ids);

    // Identity connectivity and deterministic representative corners.
    const neighborIds = new Map();
    const representative = new Map();
    const boundaryEdgesByIdentity = new Map();
    for (let c = 0; c < ids.length; c++) {
        if (! representative.has(ids[c])) representative.set(ids[c], c);
    }
    for (const record of edgeMap.values()) {
        const [r0, r1] = record.faces;
        const addNeighbor = (a, b, edge) => {
            if (! neighborIds.has(a)) neighborIds.set(a, new Map());
            neighborIds.get(a).set(b, representative.get(b));
            if (edge.faces.length === 1) {
                if (! boundaryEdgesByIdentity.has(a)) boundaryEdgesByIdentity.set(a, []);
                const boundaryEdges = boundaryEdgesByIdentity.get(a);
                boundaryEdges.push(edge);
                if (boundaryEdges.length > 2) {
                    throw new Error(`LoopSubdivision: vertex ${a} touches more than two boundary edges, geometry is not a 2-manifold`);
                }
            }
        };
        addNeighbor(record.lo, record.hi, record);
        addNeighbor(record.hi, record.lo, record);
    }

    const oldSpecs = new Array(ids.length);
    for (let f = 0; f < faceCount; f++) {
        for (let v = 0; v < 3; v++) {
            const corner = f * 3 + v;
            const id = ids[corner];
            if (oldSpecs[corner] !== undefined) continue;

            const boundaryEdges = boundaryEdgesByIdentity.get(id);
            const onBoundary = boundaryEdges !== undefined;

            if (onBoundary && boundaryEdges.length !== 2) {
                throw new Error(`LoopSubdivision: boundary vertex ${id} must touch exactly two boundary edges, geometry is not a 2-manifold`);
            }

            if (params.preserveEdges && onBoundary) {
                oldSpecs[corner] = { id, refs: [[corner, 1]], lin: [[corner, 1]] };
                continue;
            }

            let refs;
            if (onBoundary) {
                // Boundary old point: 3/4 own, 1/8 for each of the two boundary neighbors.
                const boundaryId0 = boundaryEdges[0].lo === id ? boundaryEdges[0].hi : boundaryEdges[0].lo;
                const boundaryId1 = boundaryEdges[1].lo === id ? boundaryEdges[1].hi : boundaryEdges[1].lo;
                refs = [
                    [corner, 0.75],
                    [representative.get(boundaryId0), 0.125],
                    [representative.get(boundaryId1), 0.125],
                ];
            } else {
                // Interior old point: Loop's beta (blended toward heavy corner by 'weight').
                const neighbors = neighborIds.get(id);
                const k = neighbors.size;
                const beta = 1 / k * ((5 / 8) - Math.pow((3 / 8) + (1 / 4) * Math.cos(2 * Math.PI / k), 2));
                const heavy = (1 / k) / k;
                const weight = lerp(heavy, beta, params.weight === undefined ? 1 : params.weight);
                const startWeight = 1.0 - (weight * k);
                // Positions are identity consistent, so each neighbor contributes once via a
                // representative corner regardless of how many UV seam copies it has.
                refs = [ [corner, startWeight] ];
                for (const [neighborId, neighborCorner] of neighbors) {
                    refs.push([neighborCorner, weight]);
                }
            }
            oldSpecs[corner] = { id, refs, lin: [[corner, 1]] };
        }
    }

    const edgeBases = new Map();
    const edgeSpec = (face, edgeIndex) => {
        const record = faceEdges[face][edgeIndex];
        let base = edgeBases.get(record.key);
        if (base === undefined) {
            // Geometric weights are shared by every face incident to the same edge identity.
            let refs;
            if (record.faces.length === 1) {
                // Boundary new point is the edge midpoint.
                const only = record.faces[0];
                refs = [ [only.ca, 0.5], [only.cb, 0.5] ];
            } else {
                // Interior edge point: 3/8 endpoints, 1/8 each opposite corner.
                const [r0, r1] = record.faces;
                const oppositeOf = (inc) => {
                    const f0 = inc.face * 3;
                    const used = new Set([inc.ca, inc.cb]);
                    for (let c = f0; c < f0 + 3; c++) if (! used.has(c)) return c;
                };
                refs = [
                    [r0.ca, 0.375], [r0.cb, 0.375],
                    [oppositeOf(r0), 0.125], [oppositeOf(r1), 0.125],
                ];
            }
            base = { id: allocateEdgeId(record), refs };
            edgeBases.set(record.key, base);
        }

        // UVs stay face linear: each incident face interpolates its own seam side endpoints.
        const incidence = record.faces[0].face === face ? record.faces[0] : record.faces[1];
        const lin = [ [incidence.ca, 0.5], [incidence.cb, 0.5] ];
        return { id: base.id, refs: base.refs, lin };
    };

    const triangles = [];
    const idsOut = [];
    for (let f = 0; f < faceCount; f++) {
        const c0 = f * 3;
        const c1 = c0 + 1;
        const c2 = c0 + 2;
        const o0 = oldSpecs[c0];
        const o1 = oldSpecs[c1];
        const o2 = oldSpecs[c2];
        const m01 = edgeSpec(f, 0);
        const m12 = edgeSpec(f, 1);
        const m20 = edgeSpec(f, 2);

        triangles.push([o0, m01, m20]);
        triangles.push([o1, m12, m01]);
        triangles.push([o2, m20, m12]);
        triangles.push([m01, m12, m20]);
    }

    for (const triangle of triangles) for (const spec of triangle) idsOut.push(spec.id);
    const loop = topologyEmit(existing, triangles, ids, idsOut, null, true);
    topologySmoothNormals(loop, idsOut);
    return loop;
}

/**
 * Topology aware coplanar presplit. The same edge selection rules apply, but edges only count as
 * shared when both faces reference the same identities; coincident faces of touching components
 * are never treated as neighbors.
 */
function topologyEdgeSplit(geometry, params = {}) {
    const { existing, ids } = topologyPrepare(geometry);
    const posAttribute = existing.getAttribute('position');
    const { faceCount, faceEdges } = topologyBuild(ids, posAttribute);
    const allocateEdgeId = topologyEdgeIdAllocator(ids);

    const normalHashes = new Array(faceCount);
    for (let f = 0; f < faceCount; f++) {
        _vector0.fromBufferAttribute(posAttribute, f * 3 + 0);
        _vector1.fromBufferAttribute(posAttribute, f * 3 + 1);
        _vector2.fromBufferAttribute(posAttribute, f * 3 + 2);
        calcNormal(_normal, _vector0, _vector1, _vector2);
        normalHashes[f] = hashFromVector(_normal);
    }

    const isShared = (record) => {
        if (record.faces.length !== 2) return false;
        return normalHashes[record.faces[0].face] === normalHashes[record.faces[1].face];
    };

    const oldSpec = (corner) => ({ id: ids[corner], refs: [[corner, 1]], lin: [[corner, 1]] });
    const midSpec = (face, edgeIndex) => {
        const record = faceEdges[face][edgeIndex];
        const incidence = record.faces[0].face === face ? record.faces[0] : record.faces[1];
        const refs = [ [incidence.ca, 0.5], [incidence.cb, 0.5] ];
        return { id: allocateEdgeId(record), refs, lin: refs };
    };

    const triangles = [];
    const triCountByFace = new Array(faceCount);
    for (let f = 0; f < faceCount; f++) {
        const c0 = f * 3;
        const c1 = c0 + 1;
        const c2 = c0 + 2;
        const e01 = faceEdges[f][0];
        const e12 = faceEdges[f][1];
        const e20 = faceEdges[f][2];
        const shared01 = isShared(e01);
        const shared12 = isShared(e12);
        const shared20 = isShared(e20);
        const sharedCount = (shared01 ? 1 : 0) + (shared12 ? 1 : 0) + (shared20 ? 1 : 0);

        const o0 = oldSpec(c0);
        const o1 = oldSpec(c1);
        const o2 = oldSpec(c2);
        const faceTriangles = [];

        if (sharedCount === 0) {
            faceTriangles.push([o0, o1, o2]);
        } else {
            const length01 = _vector0.fromBufferAttribute(posAttribute, c0).distanceTo(_temp.fromBufferAttribute(posAttribute, c1));
            const length12 = _vector1.fromBufferAttribute(posAttribute, c1).distanceTo(_temp.fromBufferAttribute(posAttribute, c2));
            const length20 = _vector2.fromBufferAttribute(posAttribute, c2).distanceTo(_temp.fromBufferAttribute(posAttribute, c0));

            if ((length01 > length12 || ! shared12) && (length01 > length20 || ! shared20) && shared01) {
                const m01 = midSpec(f, 0);
                if (shared20) {
                    const m20 = midSpec(f, 2);
                    faceTriangles.push([o0, m01, m20]);
                    faceTriangles.push([m01, o2, m20]);
                } else {
                    faceTriangles.push([o0, m01, o2]);
                }
                if (shared12) {
                    const m12 = midSpec(f, 1);
                    faceTriangles.push([m01, o1, m12]);
                    faceTriangles.push([m12, o2, m01]);
                } else {
                    faceTriangles.push([o1, o2, m01]);
                }
            } else if ((length12 > length20 || ! shared20) && shared12) {
                const m12 = midSpec(f, 1);
                if (shared01) {
                    const m01 = midSpec(f, 0);
                    faceTriangles.push([m12, m01, o1]);
                    faceTriangles.push([m01, m12, o0]);
                } else {
                    faceTriangles.push([o1, m12, o0]);
                }
                if (shared20) {
                    const m20 = midSpec(f, 2);
                    faceTriangles.push([m12, o2, m20]);
                    faceTriangles.push([m20, o0, m12]);
                } else {
                    faceTriangles.push([o2, o0, m12]);
                }
            } else if (shared20) {
                const m20 = midSpec(f, 2);
                if (shared12) {
                    const m12 = midSpec(f, 1);
                    faceTriangles.push([o2, m20, m12]);
                    faceTriangles.push([m20, o1, m12]);
                } else {
                    faceTriangles.push([o2, m20, o1]);
                }
                if (shared01) {
                    const m01 = midSpec(f, 0);
                    faceTriangles.push([o0, m01, m20]);
                    faceTriangles.push([m01, o1, m20]);
                } else {
                    faceTriangles.push([o0, o1, m20]);
                }
            } else {
                faceTriangles.push([o0, o1, o2]);
            }
        }

        triCountByFace[f] = faceTriangles.length;
        triangles.push(...faceTriangles);
    }

    const idsOut = [];
    for (const triangle of triangles) for (const spec of triangle) idsOut.push(spec.id);

    // Remap material groups from input face ranges onto the actual emitted sub faces.
    const groupsOut = [];
    const groups = existing.groups;
    if (groups && groups.length > 0) {
        let pointer = 0;
        let outputVertex = 0;
        for (let f = 0; f < faceCount; f++) {
            const vertexStart = f * 3;
            while (pointer < groups.length && vertexStart >= groups[pointer].start + groups[pointer].count) pointer++;
            const group = groups[pointer];
            const count = triCountByFace[f] * 3;
            if (group && vertexStart >= group.start && vertexStart < group.start + group.count) {
                const last = groupsOut[groupsOut.length - 1];
                if (last && last.materialIndex === group.materialIndex && last.start + last.count === outputVertex) {
                    last.count += count;
                } else {
                    groupsOut.push({ start: outputVertex, count, materialIndex: group.materialIndex });
                }
            }
            outputVertex += count;
        }
    }

    const split = topologyEmit(existing, triangles, ids, idsOut, groupsOut);
    return split;
}

/////////////////////////////////////////////////////////////////////////////////////
/////   Local Functions, Hash
/////////////////////////////////////////////////////////////////////////////////////

const _positionShift = Math.pow(10, POSITION_DECIMALS);

/** Compares two numbers to see if they're almost the same */
function fuzzy(a, b, tolerance = 0.00001) {
    return ((a < (b + tolerance)) && (a > (b - tolerance)));
}

/** Generates hash strong from Number */
function hashFromNumber(num, shift = _positionShift) {
    let roundedNumber = round(num * shift);
    if (roundedNumber == 0) roundedNumber = 0; /* prevent -0 (signed 0 can effect Math.atan2(), etc.) */
    return `${roundedNumber}`;
}

/** Generates hash strong from Vector3 */
function hashFromVector(vector, shift = _positionShift) {
    return `${hashFromNumber(vector.x, shift)},${hashFromNumber(vector.y, shift)},${hashFromNumber(vector.z, shift)}`;
}

function lerp(x, y, t) {
    return (1 - t) * x + t * y;
}

function round(x) {
    return (x + ((x > 0) ? 0.5 : -0.5)) << 0;
}

/////////////////////////////////////////////////////////////////////////////////////
/////   Local Functions, Geometry
/////////////////////////////////////////////////////////////////////////////////////

function calcNormal(target, vec1, vec2, vec3) {
    _temp.subVectors(vec1, vec2);
    target.subVectors(vec2, vec3);
    target.cross(_temp).normalize();
}

function gatherAttributes(geometry) {
    const desired = [ 'position', 'normal', 'uv' ];
    const contains = Object.keys(geometry.attributes);
    const attributeList = Array.from(new Set(desired.concat(contains)));
    return attributeList;
}

function setTriangle(positions, index, step, vec0, vec1, vec2) {
    if (step >= 1) {
        positions[index + 0 + (step * 0)] = vec0.x;
        positions[index + 0 + (step * 1)] = vec1.x;
        positions[index + 0 + (step * 2)] = vec2.x;
    }
    if (step >= 2) {
        positions[index + 1 + (step * 0)] = vec0.y;
        positions[index + 1 + (step * 1)] = vec1.y;
        positions[index + 1 + (step * 2)] = vec2.y;
    }
    if (step >= 3) {
        positions[index + 2 + (step * 0)] = vec0.z;
        positions[index + 2 + (step * 1)] = vec1.z;
        positions[index + 2 + (step * 2)] = vec2.z;
    }
    if (step >= 4) {
        positions[index + 3 + (step * 0)] = vec0.w;
        positions[index + 3 + (step * 1)] = vec1.w;
        positions[index + 3 + (step * 2)] = vec2.w;
    }
}

function verifyGeometry(geometry) {
    if (geometry === undefined) {
        console.warn(`LoopSubdivision: Geometry provided is undefined`);
        return false;
    }

    if (! geometry.isBufferGeometry) {
        console.warn(`LoopSubdivision: Geometry provided is not 'BufferGeometry' type`);
        return false;
    }

    if (geometry.attributes.position === undefined) {
        console.warn(`LoopSubdivision: Geometry provided missing required 'position' attribute`);
        return false;
    }

    if (geometry.attributes.normal === undefined) {
        geometry.computeVertexNormals();
    }
    return true;
}
