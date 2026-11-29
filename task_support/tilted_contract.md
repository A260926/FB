# Tilted receiver: discrete scalar-wave contract

All lengths, pitches, origins and wavelength are in millimetres. This is a finite-grid,
propagating-only scalar angular-spectrum model. It is not a full Maxwell solver,
an energy-preserving continuum interpolation theorem, or an evanescent near-field model.
The normative operator below deliberately specifies interpolation and truncation.

## Public interface

Expose WaveGrid{size_t nx,ny; double dx,dy;}, WaveGeometry{WaveGrid source,target;
double wavelength; Vec3 translation; std::array<Vec3,3> rotation;}, and TiltedWavePlan.
rotation contains the receiver x/y/normal basis vectors expressed in the source basis;
thus q=rotation[0]*qx'+rotation[1]*qy'+rotation[2]*qz'. translation is the receiver
origin minus the source origin, also expressed in source coordinates. It is not the
world-space origin of WaveReceiver. The caller supplies consistent world frames.
Use row-major j*nx+i arrays of std::complex<double>.

TiltedWavePlan(const WaveGeometry&), forward(source complex array), adjoint(target
complex array), and phase_gradient(amplitude,phase,target_intensity) are required.
forward, adjoint and phase_gradient are const operations.
The last returns {double loss; std::vector<double> gradient;} in a named public result
type. Provide a const geometry getter. Arrays are copied or consumed synchronously;
returned arrays own their data. Configuration is copied. No shared mutable scratch.
Invalid arguments throw std::invalid_argument before any published result changes.

Each axis length is a power of two in [4,256]. Pitches and wavelength are finite and
positive, each in [1e-4,10]. Origin components have magnitude <=100. Rotation is
right-handed orthonormal within 1e-10, with rotation[2].z >= cos(35 degrees).
translation.z>0, and every receiver sample position has positive source-frame z.
All input complex components, phase, amplitude and target values must be finite.
Each complex real/imaginary component has magnitude <=1000; abs(phase)<=1e6,
amplitude is in [0,10], and target intensity in [0,1e4]. Array lengths match exactly.

## Centered unitary transforms

For N=nx*ny, spatial samples are ((i-nx/2)*dx,(j-ny/2)*dy), with integer i,j.
Signed frequency indices are k=-nx/2,...,nx/2-1 and l=-ny/2,...,ny/2-1,
stored at (l+ny/2)*nx+(k+nx/2). Frequencies are f=k/(nx*dx), g=l/(ny*dy).

A[k,l] = (1/sqrt(N)) sum_ij U[i,j] exp(-2*pi*i*(k*(i-nx/2)/nx+l*(j-ny/2)/ny)).
The inverse changes the exponent sign and has the same 1/sqrt(N) factor.
Here i in an exponential denotes sqrt(-1). The FFT implementation must respect
these signs, shifts and normalizations, including even-size Nyquist bins.

## Tilted spectral map

For each target signed frequency (f',g'), let
q'=(2*pi*f',2*pi*g',sqrt((2*pi/lambda)^2-(2*pi*f')^2-(2*pi*g')^2)).
If the radicand <=0, this output spectral slot is zero. Otherwise rotate to q=R*q'.
If q.z <= 1e-8*(2*pi/lambda), this slot is also zero. Let f=q.x/(2*pi),g=q.y/(2*pi).
Look up A at (f,g) by bilinear interpolation on the signed source frequency lattice.
Outside the closed rectangle of existing source lattice nodes, return zero: there
is no periodic wrap at the frequency-domain border. At the final node on an axis,
use that node with weight one on that axis. Do not read past the final node.

J=q.z/q'.z and C=source.dx*source.dy*sqrt(N)/(target.dx*target.dy*sqrt(M)),
where M=target.nx*target.ny. Define
B[f',g'] = C * J * exp(i*dot(q,translation)) * bilinear(A,f,g).
forward(U) is the target inverse unitary DFT of B. Masks are fixed by plan geometry.
R=identity and identical lattices reduce to ordinary propagating angular spectrum.
The general operator has interpolation/cropping, so inverse propagation is not its
adjoint. No statement of norm conservation is made for the general finite operator.

## Adjoint and phase loss

The inner product is <a,b>=sum conj(a_j)*b_j, on unweighted stored array elements.
adjoint must satisfy <forward(u),v>=<u,adjoint(v)> for complex inputs. Repeated
interpolation references accumulate; dropped output slots contribute nothing.
Forward and adjoint use exactly the same stored plan coefficients and masks.

Let u_j=amplitude_j*exp(i*phase_j), y=forward(u), target=t. Define
loss=0.5*sum_r (norm(y_r)-t_r)^2. gradient_j is the real derivative d(loss)/d(phase_j),
with geometry and amplitude fixed. This is the discrete loss, without exposure,
tone mapping, finite differences, conjugation convention changes or normalization
by the number of pixels. At zero amplitude, that phase gradient is zero.

For 4..16 grids, forward comparisons use 2e-9 absolute + 2e-9 relative tolerance.
Inner products use 2e-10 times max(1,abs(left),abs(right)); phase differences use
2e-5 absolute + 2e-5 relative tolerance on well-scaled nonsymmetric cases.
Include source collisions, cropped bins and different source/target grids.

## Receiver display and scene coupling

Define WaveReceiver in wave_renderer.hpp. Its required constructor is
WaveReceiver(const TiltedWavePlan&, const std::vector<std::complex<double>>& source,
const Vec3& source_origin, const std::array<Vec3,3>& source_axes).
source_axes is an orthonormal right-handed world frame with the same 1e-10 tolerance.
The constructor computes and owns target intensity once using plan.forward(source).
Convert plan.rotation columns and plan.translation through source_axes to obtain
the receiver world axes and origin. All world positions must be finite.
Expose Vec3 get_wave_color(const Ray&, const std::vector<Sphere>&,
const std::vector<Light>&, const WaveReceiver&).
World point origin + xaxis*x + yaxis*y corresponds to target-grid local (x,y).
The finite rectangle spans existing sample-node coordinates inclusive, not an
infinite tiled plane. Sample stored intensities bilinearly; do not interpolate
complex amplitudes and then square. Both viewing sides display the same gray.

get_wave_color accepts the receiver, original Ray, Sphere vector and Light vector.
All rays are normalized as required by original Sphere::intersect. Receiver hits
are strictly positive distance. First select the legacy sphere/ground winner by
the original strict sphere_t < ground_t rule, so ground wins an exact sphere/ground
tie. The receiver wins only when strictly closer than that legacy winner; at an
exact receiver/legacy tie retain the legacy object. This explicitly preserves
the original get_color fallback rather than imposing a different global ordering. Unsupported reflective spheres in this new
display mode are rejected. Outside the receiver rectangle or behind an earlier
legacy object, get_color supplies the original scene color. No receiver field is
recomputed per camera pixel. The unmodified get_color path remains callable.
In this display mode require every light radius to be exactly zero, with finite
position/color/intensity, so the existing direct shading is deterministic.
