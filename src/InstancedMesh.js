import Mesh from './Mesh';
import Cache from './core/Cache';
import BoundingBox from './math/BoundingBox';

var tmpBoundingBox = new BoundingBox();


/**
 * @constructor clay.InstancedMesh
 * @extends clay.Mesh
 */
var InstancedMesh = Mesh.extend(function () {
    return /** @lends clay.InstancedMesh# */ {

        /**
         * Instances array. Each object in array must have node property
         * @type Array
         * @example
         *  var node = new clay.Node()
         *  instancedMesh.instances.push({
         *      node: node
         *  });
         */
        instances: [],

        instancedAttributes: {},

        _attributesSymbols: [],

        /**
         * Source indices of the instances submitted in the ongoing render pass.
         * Null means the whole unfiltered instance array is submitted.
         * @type {number[]|null}
         * @private
         */
        _submittedSourceIndices: null,

        /**
         * Number of instances submitted in the ongoing render pass.
         * Null outside of a submission.
         * @type {number|null}
         * @private
         */
        _submittedCount: null
    };
}, function () {
    this._cache = new Cache();

    this.createInstancedAttribute('instanceMat1', 'float', 4, 1);
    this.createInstancedAttribute('instanceMat2', 'float', 4, 1);
    this.createInstancedAttribute('instanceMat3', 'float', 4, 1);
}, {

    isInstancedMesh: function () { return true; },

    getInstanceCount: function () {
        // Inside a render pass submission this is the packed instance count,
        // outside of a submission it stays the full source instance count.
        if (this._submittedCount != null) {
            return this._submittedCount;
        }
        return this.instances.length;
    },

    /**
     * Begin a render pass submission. When a filter is provided only the
     * instances passing it are kept, in source order. The packed buffers are
     * rebuilt on demand in getInstancedAttributesBuffers. Called by the
     * renderer, always paired with endInstanceSubmission.
     * @param {Function|null} filter
     * @param {clay.Renderer} [renderer] When given, the submitted-to-source
     *        mapping is persisted per GL context, including an empty selection.
     */
    beginInstanceSubmission: function (filter, renderer) {
        var sourceIndices = null;
        if (typeof filter === 'function') {
            sourceIndices = [];
            for (var i = 0; i < this.instances.length; i++) {
                if (filter(this.instances[i], i)) {
                    sourceIndices.push(i);
                }
            }
            this._submittedSourceIndices = sourceIndices;
            this._submittedCount = sourceIndices.length;
        }
        else {
            this._submittedSourceIndices = null;
            this._submittedCount = this.instances.length;
        }

        if (renderer) {
            var cache = this._cache;
            cache.use(renderer.__uid__);
            cache.put('sourceIndices', sourceIndices ? sourceIndices.slice() : null);
        }
    },

    /**
     * End the render pass submission. The selection of the previous pass is
     * dropped, so the next pass always starts from a clean state.
     */
    endInstanceSubmission: function () {
        this._submittedSourceIndices = null;
        this._submittedCount = null;
    },

    /**
     * Mapping of submitted instance index to source instance index.
     * Returns null for an unfiltered submission.
     * Pass the renderer to read the last submission stored for that GL context
     * after the pass has ended.
     * @param {clay.Renderer} [renderer]
     * @return {number[]|null}
     */
    getSubmittedSourceIndices: function (renderer) {
        if (renderer) {
            var cache = this._cache;
            cache.use(renderer.__uid__);
            var indices = cache.get('sourceIndices');
            return indices ? indices.slice() : null;
        }
        // An empty array is a valid (empty) filtered submission; only null
        // means the mesh is currently outside a filtered submission.
        return this._submittedSourceIndices === null
            ? null
            : this._submittedSourceIndices.slice();
    },

    removeAttribute: function (symbol) {
        var idx = this._attributesSymbols.indexOf(symbol);
        if (idx >= 0) {
            this._attributesSymbols.splice(idx, 1);
        }
        delete this.instancedAttributes[symbol];
    },

    createInstancedAttribute: function (symbol, type, size, divisor) {
        if (this.instancedAttributes[symbol]) {
            return;
        }
        this.instancedAttributes[symbol] = {
            symbol: symbol,
            type: type,
            size: size,
            divisor: divisor == null ? 1 : divisor,
            value: null
        };

        this._attributesSymbols.push(symbol);
    },

    getInstancedAttributesBuffers: function (renderer) {

        var cache = this._cache;

        cache.use(renderer.__uid__);

        var buffers = cache.get('buffers') || [];

        // '' denotes the unfiltered submission, 'f:...' the packed source
        // indices of a filtered submission ('f:' is the empty selection).
        var sourceIndices = this._submittedSourceIndices;
        var filterKey = sourceIndices ? ('f:' + sourceIndices.join(',')) : '';

        if (cache.isDirty('dirty') || cache.get('filterKey') !== filterKey) {
            var gl = renderer.gl;
            var submittedCount = this._submittedCount != null
                ? this._submittedCount
                : this.instances.length;

            for (var i = 0; i < this._attributesSymbols.length; i++) {
                var attr = this.instancedAttributes[this._attributesSymbols[i]];

                var bufferObj = buffers[i];
                if (!bufferObj) {
                    bufferObj = {
                        buffer: gl.createBuffer()
                    };
                    buffers[i] = bufferObj;
                }
                bufferObj.symbol = attr.symbol;
                bufferObj.size = attr.size;
                bufferObj.type = attr.type;

                var packedValue = attr.value;
                if (sourceIndices && attr.value) {
                    // Repack the attribute against the SOURCE indices. An
                    // attribute with divisor > 1 still describes the original
                    // instances: submitted slot k reads
                    // floor(sourceIndex[k] / divisor). Because a filtered
                    // stream can put instances from different source groups
                    // into one divisor block, every packed slot carries its
                    // own baked value and is fetched per instance (divisor 1).
                    bufferObj.divisor = 1;
                    var size = attr.size;
                    var divisor = attr.divisor || 1;
                    var ValueCtor = attr.value.constructor || Float32Array;
                    packedValue = new ValueCtor(submittedCount * size);
                    for (var k = 0; k < submittedCount; k++) {
                        var sourceIndex = sourceIndices[k];
                        var sourceAttrIndex = Math.floor(sourceIndex / divisor);
                        var from = sourceAttrIndex * size;
                        if (attr.value.subarray) {
                            packedValue.set(attr.value.subarray(from, from + size), k * size);
                        }
                        else {
                            for (var c = 0; c < size; c++) {
                                packedValue[k * size + c] = attr.value[from + c];
                            }
                        }
                    }
                }
                else {
                    // Unfiltered submission keeps the original divisor, so
                    // e.g. two instances sharing one attribute stay shared.
                    bufferObj.divisor = attr.divisor;
                }

                gl.bindBuffer(gl.ARRAY_BUFFER, bufferObj.buffer);
                gl.bufferData(gl.ARRAY_BUFFER, packedValue, gl.DYNAMIC_DRAW);
            }

            cache.fresh('dirty');

            cache.put('buffers', buffers);
            cache.put('filterKey', filterKey);
        }

        return buffers;
    },

    update: function (forceUpdateWorld) {
        Mesh.prototype.update.call(this, forceUpdateWorld);

        // The matrix rows are always written for every source instance;
        // filtering only repacks them at submission time.
        var arraySize = this.instances.length * 4;
        var instancedAttributes = this.instancedAttributes;

        var instanceMat1 = instancedAttributes.instanceMat1.value;
        var instanceMat2 = instancedAttributes.instanceMat2.value;
        var instanceMat3 = instancedAttributes.instanceMat3.value;
        if (!instanceMat1 || instanceMat1.length !== arraySize) {
            instanceMat1 = instancedAttributes.instanceMat1.value = new Float32Array(arraySize);
            instanceMat2 = instancedAttributes.instanceMat2.value = new Float32Array(arraySize);
            instanceMat3 = instancedAttributes.instanceMat3.value = new Float32Array(arraySize);
        }

        var sourceBoundingBox = (this.skeleton && this.skeleton.boundingBox) || this.geometry.boundingBox;
        var needUpdateBoundingBox = sourceBoundingBox != null && (this.castShadow || this.frustumCulling);
        if (needUpdateBoundingBox && this.instances.length > 0) {
            this.boundingBox = this.boundingBox || new BoundingBox();

            this.boundingBox.min.set(Infinity, Infinity, Infinity);
            this.boundingBox.max.set(-Infinity, -Infinity, -Infinity);
        }
        else {
            this.boundingBox = null;
        }

        for (var i = 0; i < this.instances.length; i++) {
            var instance = this.instances[i];
            var node = instance.node;

            if (!node) {
                throw new Error('Instance must include node');
            }
            var transform = node.worldTransform.array;
            var i4 = i * 4;
            instanceMat1[i4] = transform[0];
            instanceMat1[i4 + 1] = transform[1];
            instanceMat1[i4 + 2] = transform[2];
            instanceMat1[i4 + 3] = transform[12];

            instanceMat2[i4] = transform[4];
            instanceMat2[i4 + 1] = transform[5];
            instanceMat2[i4 + 2] = transform[6];
            instanceMat2[i4 + 3] = transform[13];

            instanceMat3[i4] = transform[8];
            instanceMat3[i4 + 1] = transform[9];
            instanceMat3[i4 + 2] = transform[10];
            instanceMat3[i4 + 3] = transform[14];

            // Update bounding box
            if (needUpdateBoundingBox) {
                tmpBoundingBox.transformFrom(sourceBoundingBox, node.worldTransform);
                this.boundingBox.union(tmpBoundingBox, this.boundingBox);
            }
        }

        this._cache.dirty('dirty');
    }
});

export default InstancedMesh;
