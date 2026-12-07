// Pure scene model + helpers shared by the browser app and headless tools.
// No DOM or WebGL dependency.

import { V3, DEG } from './math.js';
import { createPatternBundle, HS, RES, RULE_CLAMP } from './heightfield.js';
import { MARCH_DEFAULTS } from './parallax.js';

export const DEFAULT_SCENE = Object.freeze({
  pattern: 'steps',
  rule: RULE_CLAMP,
  scale: [1, 1, 1],
  camera: { azimuthDeg: 0, elevationDeg: 33, distance: 2.2, fovyDeg: 36 },
  light: { azimuthDeg: 44, elevationDeg: 32 },
  params: Object.freeze({ ...MARCH_DEFAULTS }),
  occlusionOn: true,
  highlightOcclusion: false,
});

export const LIGHT_COLOR = [1.0, 0.94, 0.84];
export const CLEAR_COLOR = [0.045, 0.055, 0.07];

export function sceneEye(camera) {
  const az = camera.azimuthDeg * DEG, el = camera.elevationDeg * DEG;
  return [
    camera.distance * Math.sin(az) * Math.cos(el),
    camera.distance * Math.sin(el),
    camera.distance * Math.cos(az) * Math.cos(el),
  ];
}

export function sceneLightDir(light) {
  const az = light.azimuthDeg * DEG, el = light.elevationDeg * DEG;
  return V3.norm([Math.sin(az) * Math.cos(el), Math.sin(el), Math.cos(az) * Math.cos(el)]);
}

// Object-space vector surface -> light, UNNORMALISED. The fragment shader
// forms lightObj = uLightDirWorld * uWorldToObj (also unnormalised); only
// xy/z matters for the marched ratio, and they must agree bit-for-bit.
export function lightDirObject(lightWorld, scale) {
  return [lightWorld[0] / scale[0], lightWorld[1] / scale[1], lightWorld[2] / scale[2]];
}

// Object-space camera height above the base plane, in height-field units.
// The fragment shader uses the identical expression on toEyeObj.z / HS.
export function viewStartZ(eyeObjZ, hs = HS) {
  return Math.min(1, Math.max(0, eyeObjZ / hs));
}

export function makeBundle(scene) {
  return createPatternBundle(scene.pattern, scene.rule, RES);
}
