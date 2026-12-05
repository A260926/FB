// Pure-JS mirror of internal/transform and the frame semantics in
// internal/project. Same conventions: quaternions are {w,x,y,z} scalar
// first, transforms are {p:{x,y,z}, q:{w,x,y,z}}, stored in millimetres.

export function vec3(x = 0, y = 0, z = 0) {
  return { x, y, z };
}

export function identity() {
  return { p: vec3(), q: { w: 1, x: 0, y: 0, z: 0 } };
}

export const vadd = (a, b) => vec3(a.x + b.x, a.y + b.y, a.z + b.z);
export const vsub = (a, b) => vec3(a.x - b.x, a.y - b.y, a.z - b.z);
export const vscale = (a, s) => vec3(a.x * s, a.y * s, a.z * s);
export const vdot = (a, b) => a.x * b.x + a.y * b.y + a.z * b.z;
export const vcross = (a, b) =>
  vec3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
export const vnorm = (a) => Math.sqrt(vdot(a, a));

export function qnorm(q) {
  return Math.sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
}

export function qnormalize(q) {
  const n = qnorm(q);
  if (n < 1e-15) throw new Error('zero-norm quaternion');
  return { w: q.w / n, x: q.x / n, y: q.y / n, z: q.z / n };
}

// Hamilton product: apply b then a.
export function qmul(a, b) {
  return {
    w: a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    x: a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
    y: a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
    z: a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
  };
}

export const qconj = (q) => ({ w: q.w, x: -q.x, y: -q.y, z: -q.z });

export function qrotate(q, v) {
  const r = qmul(qmul(q, { w: 0, x: v.x, y: v.y, z: v.z }), qconj(q));
  return vec3(r.x, r.y, r.z);
}

export function fromAxisAngle(axis, angleRad) {
  const n = vnorm(axis);
  if (n < 1e-15) throw new Error('zero-length rotation axis');
  const h = angleRad / 2;
  const s = Math.sin(h) / n;
  return { w: Math.cos(h), x: axis.x * s, y: axis.y * s, z: axis.z * s };
}

export function axisAngle(q) {
  // Q and -Q are the same orientation: canonicalize to w >= 0 so the
  // reported angle always belongs to the shortest rotation ([0, π]).
  if (q.w < 0) q = { w: -q.w, x: -q.x, y: -q.y, z: -q.z };
  const w = Math.min(1, Math.max(-1, q.w));
  const angle = 2 * Math.acos(w);
  const s = Math.sqrt(Math.max(0, 1 - w * w));
  if (s < 1e-12) return { axis: vec3(0, 0, 1), angle: 0 };
  return { axis: vec3(q.x / s, q.y / s, q.z / s), angle };
}

// Compose a after b: result = a ∘ b.
export function compose(a, b) {
  return { p: vadd(a.p, qrotate(a.q, b.p)), q: qmul(a.q, b.q) };
}

export function inverse(t) {
  const qi = qconj(t.q);
  return { p: vscale(qrotate(qi, t.p), -1), q: qi };
}

export const apply = (t, v) => vadd(t.p, qrotate(t.q, v));

// Shortest-arc slerp. Flips b when the dot is negative so opposite
// quaternion signs interpolate identically and never take the long way.
export function slerp(a, b, t) {
  a = qnormalize(a);
  b = qnormalize(b);
  let dot = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
  if (dot < 0) {
    b = { w: -b.w, x: -b.x, y: -b.y, z: -b.z };
    dot = -dot;
  }
  if (dot > 0.9995) {
    return qnormalize({
      w: a.w + t * (b.w - a.w),
      x: a.x + t * (b.x - a.x),
      y: a.y + t * (b.y - a.y),
      z: a.z + t * (b.z - a.z),
    });
  }
  const theta0 = Math.acos(Math.min(1, Math.max(-1, dot)));
  const theta = theta0 * t;
  const s0 = Math.cos(theta) - (dot * Math.sin(theta)) / Math.sin(theta0);
  const s1 = Math.sin(theta) / Math.sin(theta0);
  return {
    w: s0 * a.w + s1 * b.w,
    x: s0 * a.x + s1 * b.x,
    y: s0 * a.y + s1 * b.y,
    z: s0 * a.z + s1 * b.z,
  };
}

export const lerpPoint = (a, b, t) =>
  vec3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);

export function interpolate(a, b, t) {
  return { p: lerpPoint(a.p, b.p, t), q: slerp(a.q, b.q, t) };
}

// ---- Frame semantics (mirrors internal/project/operations.go) ----

export const tipWorldPose = (frame, local) => compose(frame, local);

export const flangeWorldPose = (tipWorld, toolTip) =>
  compose(tipWorld, inverse(toolTip));

export const poseInFrame = (world, frame) => compose(inverse(frame), world);

// keep_world: newBase⁻¹ ∘ oldBase ∘ localPose.
export function recalibrateKeepWorld(oldBase, newBase, local) {
  return compose(compose(inverse(newBase), oldBase), local);
}

// move_with_frame: local coordinates are intentionally untouched.
export const recalibrateMoveWithFrame = (local) => local;

export const MM_PER_INCH = 25.4;
export const toMm = (v, unit) => (unit === 'in' ? v * MM_PER_INCH : v);
export const fromMm = (v, unit) => (unit === 'in' ? v / MM_PER_INCH : v);
