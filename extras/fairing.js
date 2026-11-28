'use strict';

//
// Public fairing entry point. Builds a reusable fairing plan for a NURBS
// surface: the user supplies fixed parameter anchors and, per solve, the
// desired 3D positions of those anchors. The returned surface is a new nurbs
// object with the same degree, knots, weights and boundary mode as the source;
// only the control point positions change.
//
//   var plan = createFairingPlan(spline, { anchors: [[u, v], ...], lambda: 0.01 });
//   var result = plan.solve([/* [x, y, z] per anchor */]);
//   // result.status, result.surface, result.energy,
//   // result.constraintResidual, result.stationarityResidual
//
// See README.md (`Fairing`) for the energy definition and the status codes.
//

module.exports = require('../src/variational/fairing-plan').createFairingPlan;
