# Ray Tracer!

This is a simple ray tracer developed as a final project for CSC 471 Introduction to Graphics at Cal Poly and later extended in CSC 570.
It currently supports phong lighting, shadows, reflections, refractions, procedural textures, super sampling, and depth of field.
The only objects supported are spheres.

## Basic Ray Tracing
The basic ray tracing model is as follows.
A camera is placed in the world and rays are cast from the camera's position to points on an imaginary image plane.
A ray is used to determine what light would be going towards the camera at that point and direction.
In our case each ray represents a pixel in the output image and the resulting color of the ray determines the color output for the pixel.

## Intersections
Each ray performs an intersection test with all objects in the scene to determine the closest intersection.
The closest intersection is used to determine the resulting color.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/intersection_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/intersection.jpeg)

## Lighting
In addition to objects, lights are positioned in the world to shade the objects.

### Diffuse
Diffuse lighting is determined by computing the intensity of the light at a point on the sphere.
If the angle is close to the normal at that point then the intensity will be increased.
The intensity determines how much of the object's color to contribute.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/diffuse_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/diffuse.jpeg)

### Shadows
Shadows are incorporated into lighting.
To determine if a light source should contribute to the lighting at an intersection point a shadow ray is cast from the intersection point to the light source.
If there is an intersection before the light source then this point is in the shadow of that light source.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/shadows_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/shadows.jpeg)

### Specular
Specular lighting is calculated by computing a reflection ray by reflecting the light vector about the normal at the intersection point.
The view ray is compared to the reflection ray to determine how much specular lighting to contribute.
The more parallel the vectors are the more specular lighting will be added.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/specular_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/specular.jpeg)

## Reflections
Reflections are performed by casting rays originating from the intersection point directed along the reflection vector.
A portion of the reflected ray's color will be contributed to the original intersection point based on how reflective the surface is.
Fortunately this is fairly easy given the a recursive approach for casting rays.
There is an arbitrary limit on how many reflections a ray can perform before stopping to improve performance and eliminate potential infinite loops.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/reflections_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/reflections.jpeg)

## Refractions
Refractions occur when rays intersect refractive spheres.
The light at the intersection point is determined by blending the reflected and refracted light at that point.
A reflective ray is cast in the same way as described in the previous section.
The refractive ray is calculated by bending the original ray based on the angle of incidence and the indices of refraction of the two materials.
The amount of reflective and refractive light at the point is determined by the Fresnel equation.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/refraction_2_1_thumb.jpg" />](https://raw.github.com/marczych/RayTracer/master/samples/refraction_2_1.jpg)

## Procedural Textures and Normal Mapping
Procedural textures are a simple way to texture geometry without generating any texture files by hand.
They can be used to simulate lots of different materials such as wood, marble, granite, metal, stone, etc.
Procedural textures are typically generated using a noise function such as Perlin noise which produces coherent noise.
Given some coordinates in space the noise function will return a number between -1 and 1.
Noise functions can be used to generate procedural textures by sampling several versions of the function at different resolutions.
The resulting value is used to blend multiple colors together to get the final color.

Perlin noise can also be used to perform normal mapping in which the normals at an intersection point are modified from their original values.
This affects lighting computations so the geometry appears to be deformed from its original state.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/allMaterials_2_1_thumb.jpg" />](https://raw.github.com/marczych/RayTracer/master/samples/allMaterials_2_1.jpg)

## Super Sampling (Anti-aliasing)
Aliasing is an artifact of images that have sharp, jagged edges.
Super sampling is an anti-aliasing technique to smooth out jagged edges.
My super sampling algorithm works by casting more initial rays and averaging neighboring samples together.
For example, 2x super sampling involves calculating 4 sub points for each pixel.
The following images have 1, 2, and 3 time super sampling, respectively.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/superSamplingx1_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/superSamplingx1.jpeg)
[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/superSamplingx2_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/superSamplingx2.jpeg)
[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/superSamplingx3_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/superSamplingx3.jpeg)

## Depth of Field
Depth of field is simulated by defining a sharp plane where all objects will be in focus.
The idea is that the camera doesn't detect light at a single precise point.
The final image is composed of light coming from slightly different directions because of the size of the camera.
Any ray passing through the same point on the sharp plane will contribute to the same pixel on the image.
Slightly randomizing the originating point from the camera makes objects not on the focus plane to be out of focus.
Casting many randomized rays and averaging their results creates a blurred effect.
If few rays are cast then the resulting image will be grainy and noisy.
The images below were rendered by casting hundreds of rays per pixel to reduce this effect.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/line_4_300_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/line_4_300.jpeg)
[<img src="https://raw.github.com/marczych/RayTracer/master/samples/lineFar_4_300_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/lineFar_4_300.jpeg)

## Final Renders
__Note:__ Images rendered on a 4-core machine using OpenMP.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/ballsInAPit_2_60_thumb.jpg" />](https://raw.github.com/marczych/RayTracer/master/samples/ballsInAPit_2_60.jpg)

1,665,574,078 rays in 1121m33.392s (2x super sampling and 60 rays per pixel for depth of field)

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/texturesInYoFace_3_1_thumb.jpg" />](https://raw.github.com/marczych/RayTracer/master/samples/texturesInYoFace_3_1.jpg)

66,818,420 rays in 8m14.464s (3x super sampling)

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/tumbledStones_3_1_thumb.jpg" />](https://raw.github.com/marczych/RayTracer/master/samples/tumbledStones_3_1.jpg)

104,733,878 rays in 11m58.162s (3x super sampling)

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/ballsOnAPlaneClose_3_1_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/ballsOnAPlaneClose_3_1.jpeg)
[<img src="https://raw.github.com/marczych/RayTracer/master/samples/ballsOnAPlane_2_50_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/ballsOnAPlane_2_50.jpeg)
[<img src="https://raw.github.com/marczych/RayTracer/master/samples/triangleSpheres_4_300_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/triangleSpheres_4_300.jpeg)

## Thin-film material preview

A separate preview path renders stacks of planar multilayer coatings on top
of a thick, phase-incoherent substrate without treating the whole stack as a
single Fresnel surface or multiplying per-layer reflectances. It reuses the
production `Triangle`, `Sphere` and `BSP` intersection code; the ordinary
point-light scene path is unchanged.

### Optical resource: `ThinFilm` (`src/ThinFilm.h/.cpp`)

A `ThinFilm` stores a left-to-right stack of isotropic, non-magnetic planar
layers between two semi-infinite ambient media. The constructor copies every
input, so later mutations of the caller's vectors never affect a resource.

* Wavelengths: 1 to 64 strictly increasing vacuum wavelengths in nanometres,
  each in `[300, 900]`.
* Layers: at most 64. Each layer has, at every wavelength slot, a complex
  index `n + i*k` (`0.1 <= n <= 10`, `0 <= k <= 10`), a thickness in
  nanometres (`[0, 1e6]`) and a `coherent` flag.
* Ambient indices: real values in `[0.1, 10]`, supplied per wavelength for
  both the left and right side.
* An incoherent layer must have `k == 0` at every wavelength. A zero-thickness
  layer is ignored entirely (no phase and no phase randomization).
* Any malformed input throws `std::invalid_argument` carrying a reason; no
  fabricated zero light is ever returned.

The time convention is `exp(-i*omega*t)`; a forward wave carries
`exp(i*2*pi*n*cos(theta)*d/lambda)`, and the passive branch decays forward.
`query(slot, cosTheta, side)` returns `Rs,Ts,As`, `Rp,Tp,Ap` and the
unpolarized averages `R,T,A`. `cosTheta` is the incident cosine in the entry
medium and must be in `(0, 1]`. `T` is the normal power fraction crossing a
boundary (`Re(q_out/q_in)|t|^2`), not the squared transmission amplitude, and
`R + T + A = 1`. A non-throwing `tryQuery` reports the reason on failure.
Querying from `THINFILM_FROM_RIGHT` reverses the layer order and swaps the two
ambients. An incoherent layer with no propagating mode (total internal
reflection / evanescence) fails the query with a reason rather than inventing
a result.

Coherent layers keep complex amplitudes and all multiple-reflection
interference via a generalized Airy recursion; the only exponential evaluated
is `exp(2 i delta)`, whose magnitude is at most one on the passive branch, so
absorbing or evanescent coherent layers stay finite and stable even at
1e6 nm. Incoherent layers sum all round trips in power (reflected light is
retained, never dropped) and break the phase lock to neighbouring films.
The conventions follow Steven J. Byrnes, "Multilayer optical calculations",
https://arxiv.org/abs/1603.02720.

### Preview tracer: `FilmTracer` (`src/FilmTracer.h/.cpp`)

Construct a `FilmTracer` from a `RayTracer` whose scene has been read and
whose `bsp` is already built, and declare the shared spectral grid size.

* `bindFilm(triangle, film)` attaches an independent `ThinFilm` resource to a
  production `Triangle` (films are not supported on other object types). The
  triangle's winding normal faces the resource's left side; a back-face hit
  automatically uses the reversed film order. The resource is held through a
  `std::shared_ptr<const ThinFilm>`, so the caller may release its copy and
  the `FilmTracer` keeps the resource alive.
* `bindTerminal(object, spectrum)` makes any object (typically a sphere) an
  emissive terminal with one finite, non-negative radiance value per grid
  slot. An object without a terminal spectrum is black. A ray that hits
  nothing returns the supplied background spectrum.
* The `RayTracer`, its `Object`s and the bound spectra must outlive every
  trace. Multiple `FilmTracer`s may wrap the same `RayTracer`; bindings and
  per-trace accumulators are per-tracer and never shared.

One trace carries the entire spectrum: each geometric branch queries the
production BSP exactly once, then every wavelength is scaled by its own
unpolarized `R` (reflected branch) or `T` (transmitted branch). The external
media on both sides of every film are index one, so the net transmission
direction is unchanged while the reflected ray uses the real hit normal.
Absorbed power leaves the path and is never renormalized. Different films only
add radiance; no propagation phase is carried between films.

**Scalar polarization approximation:** at every film event the incident light
is treated as unpolarized, so the `s` and `p` responses are averaged into
scalar `R` and `T` before the two branches are continued. Polarization state
is therefore not propagated between film events.

A branch is pruned only when its coefficient is strictly zero across the whole
spectrum; no brightness-threshold culling is performed. `trace` takes a maximum
film-event count and a maximum BSP-query count, both incremented only for work
actually performed. With an event budget of zero, direct terminals and the
background are still visible, but no film can be crossed. Exhausting either
budget returns an incomplete result with a reason and an intentionally empty
spectrum / zeroed RGB rather than a plausible but partial image. Changing the
wavelength count does not multiply BSP queries for the same geometry.

RGB is produced only after all films are traversed, by dotting the accumulated
spectrum with three caller-supplied non-negative discrete response weight
vectors; no guessed color spectrum or per-film RGB filter is introduced.

### Calling example

```cpp
RayTracer scene(64, 48, 1, 1, 1);
std::istringstream input("cameraPosition 0 0 5\ncameraLookAt 0 0 0\n"
 "cameraUp 0 1 0\ncameraScreenWidth 4\n"
 "triangle -10 -10 0  10 -10 0  0 10 0 FlatColor 0.8 0.8 0.8 null\n");
scene.readScene(input); // builds the BSP

std::vector<double> wavelengths{550.0};
ThinFilmLayer layer;
layer.n = {1.5}; layer.k = {0.0};
layer.thickness = 550.0 / (4.0 * 1.5); layer.coherent = true;
auto film = std::make_shared<ThinFilm>(wavelengths,
 std::vector<ThinFilmLayer>{layer},
 std::vector<double>{1.0}, std::vector<double>{1.0});

FilmTracer preview(scene, 1);
preview.bindFilm(scene.objects[0], film);

std::vector<std::vector<double>> rgbWeights{
 std::vector<double>{1.0}, std::vector<double>{1.0},
 std::vector<double>{1.0}};
FilmTracer::TraceResult result = preview.trace(
 Vector(0, 0, 5), Vector(0, 0, -1),
 std::vector<double>{0.0}, rgbWeights,
 /*maxFilmEvents=*/16, /*maxBspQueries=*/10000);
if (!result.complete) {
   // result.reason explains which budget was exhausted.
}
// result.spectrum[0], result.rgb[0..2]
```

The numerical checks in `checks/film_target.cpp` (groups `optics`,
`coherence`, `transport`) also render a 64x48 TGA through the production
`Image` class showing the same film at different angles and read the file back
to verify its dimensions and representative pixels against an independent
linear-color reference.
