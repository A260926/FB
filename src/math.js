// Small dependency-free vector/matrix helpers.
// Matrices for WebGL are column-major.

export const V3 = {
  sub: (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]],
  dot: (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2],
  cross: (a, b) => [
    a[1] * b[2] - a[2] * b[1],
    a[2] * b[0] - a[0] * b[2],
    a[0] * b[1] - a[1] * b[0],
  ],
  len: (a) => Math.hypot(a[0], a[1], a[2]),
  norm: (a) => {
    const l = Math.hypot(a[0], a[1], a[2]);
    return l > 0 ? [a[0] / l, a[1] / l, a[2] / l] : [0, 0, 0];
  },
};

export const DEG = Math.PI / 180;

// Column-major 4x4.
export function mat4Mul(a, b) {
  const out = new Float32Array(16);
  for (let c = 0; c < 4; c++) {
    for (let r = 0; r < 4; r++) {
      let s = 0;
      for (let k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k];
      out[c * 4 + r] = s;
    }
  }
  return out;
}

export function perspective(fovy, aspect, near = 0.05, far = 100) {
  const f = 1 / Math.tan(fovy / 2);
  const nf = 1 / (near - far);
  return new Float32Array([
    f / aspect, 0, 0, 0,
    0, f, 0, 0,
    0, 0, (far + near) * nf, -1,
    0, 0, 2 * far * near * nf, 0,
  ]);
}

export function lookAt(eye, target, up) {
  const z = V3.norm(V3.sub(eye, target));
  let x = V3.norm(V3.cross(up, z));
  if (V3.len(x) < 1e-8) x = [1, 0, 0];
  const y = V3.cross(z, x);
  return new Float32Array([
    x[0], y[0], z[0], 0,
    x[1], y[1], z[1], 0,
    x[2], y[2], z[2], 0,
    -V3.dot(x, eye), -V3.dot(y, eye), -V3.dot(z, eye), 1,
  ]);
}

// ---- orbit camera -----------------------------------------------------

export function cameraEye(target, azimuthDeg, elevationDeg, distance) {
  const az = azimuthDeg * DEG, el = elevationDeg * DEG;
  return [
    target[0] + distance * Math.sin(az) * Math.cos(el),
    target[1] + distance * Math.sin(el),
    target[2] + distance * Math.cos(az) * Math.cos(el),
  ];
}

export function cameraBasis(eye, target, up = [0, 1, 0]) {
  const forward = V3.norm(V3.sub(target, eye));
  let right = V3.norm(V3.cross(forward, up));
  if (V3.len(right) < 1e-8) right = [1, 0, 0];
  const camUp = V3.cross(right, forward);
  return { eye, forward, right, up: camUp };
}

// World-space ray through an NDC point (x,y in [-1,1], y up).
export function rayFromNdc(camera, ndcX, ndcY, aspect, fovY) {
  const ty = Math.tan(fovY / 2);
  const { right, up, forward } = camera;
  const dir = V3.norm([
    forward[0] + right[0] * ndcX * ty * aspect + up[0] * ndcY * ty,
    forward[1] + right[1] * ndcX * ty * aspect + up[1] * ndcY * ty,
    forward[2] + right[2] * ndcX * ty * aspect + up[2] * ndcY * ty,
  ]);
  return { origin: camera.eye, dir };
}
