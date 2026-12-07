// Analytic ramp: exact solve of the view ray against a linear height field.
//
// The height field is H(u) = SLOPE * u (independent of v). The camera ray in
// object space is parameterised with z (vertical depth) as the parameter:
//
//   u(z) = u0 + z * HS * (Vx / Vz)
//   v(z) = v0 + z * HS * (Vy / Vz)
//
// and a hit needs z = H(u(z)), i.e.
//
//   z = SLOPE * (u0 + z * HS * Vx / Vz)
//   z (1 - SLOPE * HS * Vx / Vz) = SLOPE * u0
//
//   z_hit = SLOPE * u0 / (1 - k),      k = SLOPE * HS * Vx / Vz
//   u_hit = u0 + z_hit * HS * Vx / Vz
//   v_hit = v0 + z_hit * HS * Vy / Vz
//
// Since Vx/Vz only involves the RATIO of direction components, and the
// scaled camera position produces that ratio in object space, the closed
// form holds under any non-uniform wall scale.

export const RAMP_SLOPE = 0.42;
export const RAMP_HS = 0.15; // independent from the wall demo's HS; see rows


// Exact height of the analytic ramp (clamped / repeated via the sampler).
export function rampHeight(u, _v) {
  return RAMP_SLOPE * u;
}

// Closed-form hit for a view direction expressed in the SAME object frame
// used by the marcher (surface -> eye, so the z component is positive).
export function rampClosedForm(u0, v0, viewDirObj, slope = RAMP_SLOPE, hs = RAMP_HS) {
  const vz = viewDirObj[2];
  if (!(vz > 0)) return null; // camera must be in front of the wall
  const k = slope * hs * viewDirObj[0] / vz;
  const denom = 1 - k;
  if (Math.abs(denom) < 1e-9) return null; // grazing along the ramp: no finite hit
  const z = slope * u0 / denom;
  if (z < 0) return null;
  return {
    u: u0 + z * hs * viewDirObj[0] / vz,
    v: v0 + z * hs * viewDirObj[1] / vz,
    z,
    k,
    denom,
  };
}

// Tangent-space (u,v) offsets predicted by the parallax formula for a height
// fluctuation dh: duv = - dh * HS * Vxy / Vz. Useful for the reference table.
export function rampAnalyticDuv(u0, v0, viewDirObj, slope = RAMP_SLOPE, hs = RAMP_HS) {
  const hit = rampClosedForm(u0, v0, viewDirObj, slope, hs);
  if (!hit) return null;
  return { du: hit.u - u0, dv: hit.v - v0, z: hit.z };
}

export function rampAnalyticSampler(rule = 'clamp') {
  const clamp01 = (x) => (x < 0 ? 0 : x > 1 ? 1 : x);
  const resolve = (uv) => {
    if (rule === 'repeat') return [uv[0] - Math.floor(uv[0]), uv[1] - Math.floor(uv[1])];
    return [clamp01(uv[0]), clamp01(uv[1])];
  };
  return {
    rule,
    heightAtUv(u, v) {
      const p = resolve([u, v]);
      return rampHeight(p[0], p[1]);
    },
    heightAt(uv) {
      const p = resolve(uv);
      return rampHeight(p[0], p[1]);
    },
  };
}
