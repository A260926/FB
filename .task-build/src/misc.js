"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.isU32 = exports.deepClone = exports.matrixToBytes = exports.IDENTITY_MATRIX = exports.rotationMatrix = exports.intoTimescale = exports.lastPresentedSample = exports.last = exports.ascii = exports.fixed_2_30 = exports.fixed_16_16 = exports.fixed_8_8 = exports.i64 = exports.u64 = exports.i32 = exports.u32 = exports.u24 = exports.i16 = exports.u16 = exports.u8 = void 0;
let bytes = new Uint8Array(8);
let view = new DataView(bytes.buffer);
const u8 = (value) => {
    return [(value % 0x100 + 0x100) % 0x100];
};
exports.u8 = u8;
const u16 = (value) => {
    view.setUint16(0, value, false);
    return [bytes[0], bytes[1]];
};
exports.u16 = u16;
const i16 = (value) => {
    view.setInt16(0, value, false);
    return [bytes[0], bytes[1]];
};
exports.i16 = i16;
const u24 = (value) => {
    view.setUint32(0, value, false);
    return [bytes[1], bytes[2], bytes[3]];
};
exports.u24 = u24;
const u32 = (value) => {
    view.setUint32(0, value, false);
    return [bytes[0], bytes[1], bytes[2], bytes[3]];
};
exports.u32 = u32;
const i32 = (value) => {
    view.setInt32(0, value, false);
    return [bytes[0], bytes[1], bytes[2], bytes[3]];
};
exports.i32 = i32;
const u64 = (value) => {
    view.setUint32(0, Math.floor(value / 2 ** 32), false);
    view.setUint32(4, value, false);
    return [bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7]];
};
exports.u64 = u64;
/** 64-bit signed, used by edit list version 1 media_time fields. */
const i64 = (value) => {
    if (!Number.isSafeInteger(value)) {
        throw new TypeError(`Value ${value} does not fit in a signed 64-bit MP4 field.`);
    }
    view.setBigInt64(0, BigInt(value), false);
    return [bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7]];
};
exports.i64 = i64;
const fixed_8_8 = (value) => {
    view.setInt16(0, 2 ** 8 * value, false);
    return [bytes[0], bytes[1]];
};
exports.fixed_8_8 = fixed_8_8;
const fixed_16_16 = (value) => {
    view.setInt32(0, 2 ** 16 * value, false);
    return [bytes[0], bytes[1], bytes[2], bytes[3]];
};
exports.fixed_16_16 = fixed_16_16;
const fixed_2_30 = (value) => {
    view.setInt32(0, 2 ** 30 * value, false);
    return [bytes[0], bytes[1], bytes[2], bytes[3]];
};
exports.fixed_2_30 = fixed_2_30;
const ascii = (text, nullTerminated = false) => {
    let bytes = Array(text.length).fill(null).map((_, i) => text.charCodeAt(i));
    if (nullTerminated)
        bytes.push(0x00);
    return bytes;
};
exports.ascii = ascii;
const last = (arr) => {
    return arr && arr[arr.length - 1];
};
exports.last = last;
const lastPresentedSample = (samples) => {
    let result = undefined;
    for (let sample of samples) {
        if (!result || sample.presentationTimestamp > result.presentationTimestamp) {
            result = sample;
        }
    }
    return result;
};
exports.lastPresentedSample = lastPresentedSample;
const intoTimescale = (timeInSeconds, timescale, round = true) => {
    let value = timeInSeconds * timescale;
    return round ? Math.round(value) : value;
};
exports.intoTimescale = intoTimescale;
const rotationMatrix = (rotationInDegrees) => {
    let theta = rotationInDegrees * (Math.PI / 180);
    let cosTheta = Math.cos(theta);
    let sinTheta = Math.sin(theta);
    // Matrices are post-multiplied in MP4, meaning this is the transpose of your typical rotation matrix
    return [
        cosTheta, sinTheta, 0,
        -sinTheta, cosTheta, 0,
        0, 0, 1
    ];
};
exports.rotationMatrix = rotationMatrix;
exports.IDENTITY_MATRIX = (0, exports.rotationMatrix)(0);
const matrixToBytes = (matrix) => {
    return [
        (0, exports.fixed_16_16)(matrix[0]), (0, exports.fixed_16_16)(matrix[1]), (0, exports.fixed_2_30)(matrix[2]),
        (0, exports.fixed_16_16)(matrix[3]), (0, exports.fixed_16_16)(matrix[4]), (0, exports.fixed_2_30)(matrix[5]),
        (0, exports.fixed_16_16)(matrix[6]), (0, exports.fixed_16_16)(matrix[7]), (0, exports.fixed_2_30)(matrix[8])
    ];
};
exports.matrixToBytes = matrixToBytes;
const deepClone = (x) => {
    if (!x)
        return x;
    if (typeof x !== 'object')
        return x;
    if (Array.isArray(x))
        return x.map(exports.deepClone);
    return Object.fromEntries(Object.entries(x).map(([key, value]) => [key, (0, exports.deepClone)(value)]));
};
exports.deepClone = deepClone;
const isU32 = (value) => {
    return value >= 0 && value < 2 ** 32;
};
exports.isU32 = isU32;
