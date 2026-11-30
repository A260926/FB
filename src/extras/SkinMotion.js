// Optional dual-pose skinning vertex shader for GLTFSkin motion history.
//
// Uses the GLTFSkin world-space bone matrix convention: each palette entry is
// `joint.worldMatrix * joint.bindInverse`, applied directly to the skinned
// position. The mesh world matrix is intentionally ignored (GLTFSkin draws
// with an identity world matrix), and the motion matrices are view*projection
// only, so no model matrix is applied here.
//
// Uniforms supplied per draw by GLTFSkin
//   boneTexture, boneTextureSize                 -> current frozen pose
//   previousBoneTexture, previousBoneTextureSize -> previous frozen pose
//   motionViewProjectionMatrix                   -> current camera view*projection
//   previousMotionViewProjectionMatrix           -> previous camera view*projection
//   motionHistoryValid                           -> whether both histories are contiguous
export const skinMotionVertex = /* glsl */ `
precision highp float;

attribute vec3 position;
attribute vec4 skinIndex;
attribute vec4 skinWeight;

uniform mat4 motionViewProjectionMatrix;
uniform mat4 previousMotionViewProjectionMatrix;

uniform sampler2D boneTexture;
uniform int boneTextureSize;
uniform sampler2D previousBoneTexture;
uniform int previousBoneTextureSize;

uniform bool motionHistoryValid;

varying vec2 vMotion;

vec2 boneTexelUV(float textureSize, float texelIndex) {
    float x = mod(texelIndex, textureSize);
    float y = floor(texelIndex / textureSize);
    return (vec2(x, y) + 0.5) / textureSize;
}

mat4 readBoneMatrix(sampler2D texture, float textureSize, float boneIndex) {
    float base = boneIndex * 4.0;
    vec4 c0 = texture2D(texture, boneTexelUV(textureSize, base));
    vec4 c1 = texture2D(texture, boneTexelUV(textureSize, base + 1.0));
    vec4 c2 = texture2D(texture, boneTexelUV(textureSize, base + 2.0));
    vec4 c3 = texture2D(texture, boneTexelUV(textureSize, base + 3.0));
    return mat4(c0, c1, c2, c3);
}

vec4 skinWorldPosition(sampler2D texture, float textureSize, vec3 localPosition) {
    mat4 bone0 = readBoneMatrix(texture, textureSize, skinIndex.x);
    mat4 bone1 = readBoneMatrix(texture, textureSize, skinIndex.y);
    mat4 bone2 = readBoneMatrix(texture, textureSize, skinIndex.z);
    mat4 bone3 = readBoneMatrix(texture, textureSize, skinIndex.w);

    vec4 local = vec4(localPosition, 1.0);
    vec4 world = vec4(0.0);
    world += skinWeight.x * (bone0 * local);
    world += skinWeight.y * (bone1 * local);
    world += skinWeight.z * (bone2 * local);
    world += skinWeight.w * (bone3 * local);
    return world;
}

void main() {
    float currentSize = float(boneTextureSize);
    float previousSize = float(previousBoneTextureSize);

    vec4 currentWorld = skinWorldPosition(boneTexture, currentSize, position);
    vec4 previousWorld = skinWorldPosition(previousBoneTexture, previousSize, position);

    vec4 currentClip = motionViewProjectionMatrix * currentWorld;
    vec4 previousClip = previousMotionViewProjectionMatrix * previousWorld;

    gl_Position = currentClip;

    vec2 currentNDC = currentClip.xy / currentClip.w;
    vec2 previousNDC = previousClip.xy / previousClip.w;
    vMotion = motionHistoryValid ? currentNDC - previousNDC : vec2(0.0);
}
`;
