# Tensor-texture transmission and fitting

This is a monochromatic forward/inverse rendering mode. The world tensor is an optical model defined below, not an extension of the legacy Phong material. Use double for propagation, derivatives and solving. No mirror/refraction/scattering extension is requested. Source geometry and camera remain fixed throughout fitting.

## Public C++17 interface

New headers in `src/polar` are self-contained; declarations in `ray_tracer.hpp` expose these three const methods of RayTracer:
```cpp
polar::Linearization LinearizePolar(const polar::TensorTexture&,
    const std::vector<polar::Observation>&, std::size_t steps_per_cell) const;
polar::Frame RenderPolar(const polar::TensorTexture&, polar::Stokes incident,
    Vec3f reference, double analyzer, std::size_t steps_per_cell) const;
polar::FitResult FitPolar(const polar::TensorTexture&,
    const std::vector<polar::Observation>&, const polar::FitOptions&) const;
```
The supporting public types in namespace polar are:
```cpp
using Tensor = std::array<double,6>; // xx, yy, zz, xy, xz, yz
class TensorTexture {
public:
    TensorTexture(std::array<std::size_t,3> dimensions, Vec3f lo, Vec3f hi,
                  const std::vector<Tensor>& nodes);
    const std::vector<Tensor>& data() const;
};
struct Stokes { double I,Q,U,V; };
struct Observation {
    Ray ray; Vec3f reference; Stokes incident;
    double analyzer, target, weight;
};
class Linearization {
public:
    std::vector<double> values;
    std::vector<Stokes> states;
    std::vector<double> Jvp(const std::vector<Tensor>& direction) const;
    std::vector<Tensor> Vjp(const std::vector<double>& weights) const;
};
struct Frame {
    std::size_t width,height;
    std::vector<double> intensity;
    std::vector<Stokes> states;
};
struct FitOptions {
    std::size_t steps_per_cell=2, max_iterations=20, cg_iterations=128,
                step_halvings=20;
    double lambda=0.0, mu=1e-6, gradient_tolerance=1e-7,
           cg_relative_tolerance=1e-9, armijo=1e-4;
};
struct FitResult {
    TensorTexture texture;
    bool converged;
    std::vector<double> objective;
    std::size_t accepted_steps;
    double gradient_inf, normal_residual;
};
```
Additional accessors/private members are fine. TensorTexture copies its node data; result textures and linearizations own all field-dependent values/stencils they need. Out-of-line production logic must live in all three required .cpp files: texture storage/sampling, ordered transport/linearization, and inverse solve respectively. A dummy source anchor is insufficient.

## Ray, basis and texture model

Dimensions are vertex counts >=2; nodes are x fastest, then y, then z. The world AABB has finite lo<hi on each axis. Interpolate each of the six tensor entries trilinearly between the grid vertices, reconstructing symmetric B. There is no mip/nearest lookup and no interpolation of normalized optic axes. Tensor entries may have either sign. Their isotropic component is intentionally unobservable; the mu term below regularizes that null space.

Normalize the supplied finite nonzero ray direction to d. Use existing Object::Intersects on this world-distance ray to find the nearest positive surface, sharing the ordinary tracer's actual nearest-hit selection helper rather than writing another sphere/quad/etc intersection. The endpoint is that distance or infinity on a miss. Clip the ray against the field AABB and [0,endpoint]. A surface behind the box does not extend the field. The terminal radiance multiplier is the hit object's actual SampleColor(hit,NormalAt(hit)).x/255, or the configured solid background red/255 on a miss. The new mode rejects an image background; old rendering keeps all its behavior. Source objects are treated as opaque unlit terminals in this mode regardless of Phong fields. Empty field segments preserve the terminal Stokes exactly.

The camera ray points toward the scene but light propagates in k=-d. Let u be the normalized projection of Observation.reference perpendicular to k, and v=cross(k,u). Reject parallel/zero references. Interpret incident Stokes and analyzer in this same basis. Start from terminalMultiplier*incident at the far end and propagate toward the camera, with physical path coordinate s increasing in direction k. I is constant. Let P=(Q,U,V), and at each position define

    g=(u^T B u - v^T B v, 2*u^T B v, 0),    dP/ds = g cross P.

A transverse-basis change u'=cos(psi)u+sin(psi)v transforms Q'=cos(2psi)Q+sin(2psi)U, U'=-sin(2psi)Q+cos(2psi)U. With analyzer'=analyzer-psi the final intensity is unchanged. Analyzer output is .5*(I+Q*cos(2*analyzer)+U*sin(2*analyzer)); retain the full Stokes, do not clamp, quantize or gamma-correct these values.

## Required discrete propagation

Partition the clipped world segment at every crossed grid plane, then divide each positive-length cell interval into steps_per_cell equal subintervals. Traverse these from far to near. At each step of length h, sample g1,g2 at s+c1*h,s+c2*h along propagation, with c1=.5-sqrt(3)/6 and c2=.5+sqrt(3)/6. Write a1=(3-2sqrt(3))/12 and a2=(3+2sqrt(3))/12. The new state is

    P_new = R(h*(a1*g1+a2*g2)) * R(h*(a2*g1+a1*g2)) * P_old,

where R(w)=exp([w]_cross) is a genuine 3D rotation; the rightmost factor acts first. Use continuous small-angle limits. This two-exponential CF4 model is the precise discrete map to differentiate. Do not replace it with commuting sums, Euler, midpoint-only rotation, or reversing the factor order. Cell-boundary zero-length intervals do not create steps. This preserves I and |P| to floating error without post-normalization. A smooth within-cell test should show fourth-order convergence under step refinement against an independent fine ODE reference.

The CF4 coefficients/order are supported by Blanes and Moan, Applied Numerical Mathematics 56 (2006), equation (43): https://personales.upv.es/~serblaza/2006APNUM.pdf . The paper is a mathematical reference, not a build dependency; do not download it at runtime.

Jvp returns derivatives of analyzer intensities with respect to the entire six-component field direction; Vjp returns its true transpose applied to scalar output weights. Differentiate both rotation exponentials and their ordered surrounding products, tensor contractions and all shared trilinear weights. Geometry, grid, basis, cell partition and sources are fixed parameters. These are derivatives of the CF4 discrete map, not of a separately approximated ODE. Preserve the derivative at zero tensor and near-zero angles. Production must use analytic derivatives, no parameter perturbations, numerical-difference Jacobian, dense Jacobian materialization or autodiff library. A linearization continues working after original arrays/tracer are edited or destroyed; repeated/interleaved Jvp/Vjp calls do not accumulate old results.

RenderPolar builds rays from Camera::CornersWorld with the same row/column interpolation and endpoint sampling as Trace. It returns floating values without changing RayTracer::image(). Camera width and height must both be >=2. Source/reference/analyzer are common to this frame. LinearizePolar uses its explicit observations, allowing multiple views to share one field.

## Global inverse problem

For a fixed initial field B0, solve over all six components at all nodes jointly:

 E(B) = .5*sum_i weight_i*(f_i(B)-target_i)^2
      + .5*lambda*sum_grid_edges ||B_p-B_q||_6^2
      + .5*mu*sum_nodes ||B_p-B0_p||_6^2.

Grid edges are unordered adjacent x/y/z vertex pairs, counted once. The six-entry norm is an ordinary Euclidean norm (do not double-weight offdiagonal entries). weight_i>0, lambda>=0, mu>0. At each outer iterate use the same production linearization for Jv and J^T. The Gauss-Newton equation is

 (J^T W J + lambda*L + mu*Id) delta = -gradient E,

where L is the componentwise graph Laplacian from the stated edge penalty. Apply this operator without forming J or a parameter-square matrix; use CG and report normal_residual=||H*delta+gradient||2/max(1,||gradient||2), recomputed from the actual CG direction and its pre-trial normal operator. normal_residual describes the last attempted linear solve, before backtracking scales the direction; it is not a nonlinear residual at the updated field. Storage must be O(nodes + recorded ray steps + observations), never O(nodes*observations) or O(nodes^2). A matrix-free Jv is required, not repeated Vjp or per-parameter rerenders.

Start from B0. If the gradient infinity norm is already <=gradient_tolerance, return converged with no step. Otherwise CG must meet cg_relative_tolerance before its direction is used; on budget exhaustion return converged=false with the last accepted field. Test t=1,1/2,...,2^(-step_halvings) and accept the first finite trial satisfying E(B+t*delta)<=E(B)+armijo*t*dot(gradient,delta). Failure to find one returns converged=false. Each trial evaluates the full production forward map and all regularizers; do not use the quadratic model as reported loss. max_iterations counts attempted outer steps. Recompute final gradient_inf from the final field and declare convergence only using this norm, never merely a small step or small data error. objective contains initial E and each accepted E only. accepted_steps=objective.size()-1. normal_residual=0 if no linear solve was needed. No global-optimum claim is required.

Reject invalid dimensions/data, nonphysical incident states (I<sqrt(Q^2+U^2+V^2)), invalid observation/reference/weight, or invalid options before publishing a result. Nonfinite intermediate/failed solve must not report convergence or publish NaNs. Inputs and the tracer's ordinary image remain unchanged on all outcomes. Empty observations are allowed: B0 is the prior, but the spatial term still applies if lambda>0.

## Numerical checks and demonstration

Use independent Rodrigues/complex-polarization calculations or high-accuracy ODE integration in tests; never call production transport to construct the reference. Noncommuting layers, far-to-near order, ray-scale world-length invariance, grid-face crossings, oblique bases and actual sphere/quad truncation must be covered. Compare Jv to two central-difference sizes and use <Jv,w>=<v,J^Tw> on nonuniform fields and shared multi-view nodes; target tolerance is 2e-6 absolute plus 2e-6 relative on ordinary-scale inputs. Include zero angles and isotropic null directions. For a small field, independently assemble a dense normal system ONLY in the test and compare a single accepted joint step, spatial coupling, actual loss/gradient and insufficient CG/outer budget. A field of unrelated per-ray solutions is incorrect.

The example generates a spatially varying tensor field and at least two views/analyzer angles, obtains synthetic observations through the real production scene, and fits from a different field. It writes before.ppm, after.ppm and fit.csv into argv[1], using RenderPolar for the images. CSV includes accepted iteration, full objective and gradient norm; report a real decrease and preserve the generated truth/input field. No external solver, model, bitmap, GPU or account is used.

Options require steps_per_cell, max_iterations and cg_iterations >=1; tolerances and mu are positive finite, lambda finite nonnegative, armijo in (0,1). step_halvings may be zero. All weights, targets, angles and tensor entries are finite, incident I>=0 and I^2>=Q^2+U^2+V^2 (allow rounding tolerance 1e-12). Fixed API consumption also checks the zero-field tangent: circular input (1,0,0,1), forward ray +z, reference +x, analyzer 0, and a spatially constant xy-tensor direction give dy=-worldLength. A white Quad cutting a unit box path in half must halve that tangent. This is a small normal-use probe, not a solution or substitute for the specified regression groups.
