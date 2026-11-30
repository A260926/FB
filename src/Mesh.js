import Renderable from './Renderable';
import glenum from './core/glenum';
import SkinPaletteCodec from './SkinPaletteCodec';

/**
 * @constructor clay.Mesh
 * @extends clay.Renderable
 */
var Mesh = Renderable.extend(/** @lends clay.Mesh# */ {
    /**
     * Used when it is a skinned mesh
     * @type {clay.Skeleton}
     */
    skeleton: null,
    /**
     * Joints indices Meshes can share the one skeleton instance and each mesh can use one part of joints. Joints indices indicate the index of joint in the skeleton instance
     * @type {number[]}
     */
    joints: null

}, function () {
    if (!this.joints) {
        this.joints = [];
    }
}, {

    /**
     * Offset matrix used for multiple skinned mesh clone sharing one skeleton
     * @type {clay.Matrix4}
     */
    offsetMatrix: null,

    /**
     * Snapshot of the latest skin palette projection result, updated on
     * every draw while skin compression is enabled. Null otherwise.
     * @type {?Object}
     */
    skinCompressionState: null,

    /**
     * Current skin palette compression binding.
     * @type {?Object}
     * @private
     */
    _skinCompression: null,

    isInstancedMesh: function () { return false; },

    isSkinnedMesh: function () {
        return !!(this.skeleton && this.joints && this.joints.length > 0);
    },

    /**
     * Enable low-rank skin palette compression with a shared codec, or
     * disable it by passing null. The codec is only borrowed: it can be
     * shared by every compatible mesh and is not destroyed when disabled.
     * Throws a RangeError on an incompatible codec or illegal maxError, in
     * which case the previous binding is kept.
     * @param {?clay.SkinPaletteCodec} codec
     * @param {number} [maxError=1e-3] Allowed surface error in world units
     * @return {clay.Mesh} this
     */
    setSkinCompression: function (codec, maxError) {
        if (codec == null) {
            this._skinCompression = null;
            this.skinCompressionState = null;
            return this;
        }
        if (maxError === undefined) {
            maxError = 1e-3;
        }
        if (!(codec instanceof SkinPaletteCodec)) {
            throw new RangeError('clay.Mesh#setSkinCompression: codec must be a clay.SkinPaletteCodec or null');
        }
        if (typeof maxError !== 'number' || !isFinite(maxError) || maxError < 0) {
            throw new RangeError('clay.Mesh#setSkinCompression: maxError must be a finite number >= 0');
        }
        // Throws a RangeError on an incompatible mesh, keeping the old binding.
        codec._assertCompatible(this);
        this._skinCompression = {
            codec: codec,
            maxError: maxError
        };
        this.skinCompressionState = null;
        return this;
    },

    clone: function () {
        var mesh = Renderable.prototype.clone.call(this);
        mesh.skeleton = this.skeleton;
        if (this.joints) {
            mesh.joints = this.joints.slice();
        }
        return mesh;
    }
});

// Enums
Mesh.POINTS = glenum.POINTS;
Mesh.LINES = glenum.LINES;
Mesh.LINE_LOOP = glenum.LINE_LOOP;
Mesh.LINE_STRIP = glenum.LINE_STRIP;
Mesh.TRIANGLES = glenum.TRIANGLES;
Mesh.TRIANGLE_STRIP = glenum.TRIANGLE_STRIP;
Mesh.TRIANGLE_FAN = glenum.TRIANGLE_FAN;

Mesh.BACK = glenum.BACK;
Mesh.FRONT = glenum.FRONT;
Mesh.FRONT_AND_BACK = glenum.FRONT_AND_BACK;
Mesh.CW = glenum.CW;
Mesh.CCW = glenum.CCW;

export default Mesh;
