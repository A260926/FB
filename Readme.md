# C++20 Raytracer with Progress Spinner

This project is a modern C++20 raytracer that generates a 3D scene with spheres, reflections, and lighting. It includes a progress spinner to show rendering progress and estimated time remaining.

It also contains a finite-grid scalar-wave extension: a tilted receiving sheet
that displays the intensity pattern produced when a phase map diffracts onto a
rotated plane. The original sphere, ground, sky and `get_color` path are
unchanged and remain available.

## Tilted scalar-wave receiver

### Scope and limits

The wave model (`tilted_wave.*`, `wave_fft.*`, `wave_renderer.*`) implements the
finite-grid, propagating-only scalar angular-spectrum operator defined in
`task_support/tilted_contract.md`. All lengths, pitches, origins and the
wavelength are in millimetres.

It deliberately is:

- a scalar, monochromatic, propagating angular-spectrum model on finite
  power-of-two grids (each axis 4..256 samples);
- based on a centered unitary DFT (radix-2 FFT) and a normative bilinear
  spectral resampling with explicit frequency cropping;
- an exact discrete operator whose adjoint is the true complex-linear adjoint
  of the same stored coefficients and masks.

It deliberately is not:

- a Maxwell/vector-field solver;
- an evanescent near-field model (slots whose in-plane wave number reaches the
  free-space circle, that map to backward components, or that fall outside the
  source frequency rectangle are set to zero);
- an energy-conserving continuum interpolation result — the general tilted
  operator resamples and crops, so inverting the propagation is not its
  adjoint and no norm-conservation claim is made for it.

### Geometry and calling convention

```cpp
WaveGrid   src{16, 16, 0.5, 0.5};                 // nx, ny, dx, dy (mm)
WaveGrid   dst{16, 8, 0.35, 0.4};
WaveGeometry geo{
    src, dst,
    /*wavelength=*/0.6,
    /*translation=*/Vec3(0.1, -0.1, 1.6),         // receiver origin, source frame
    /*rotation=*/{ex, ey, en}                     // receiver axes, source frame
};
TiltedWavePlan plan(geo);                         // copies and validates config
```

`rotation` holds the receiver x axis, y axis and normal as columns expressed in
the source basis (`q = R q'`); it must be right-handed orthonormal and its
normal may tilt at most 35 degrees from the source normal. `translation` is the
receiver origin minus the source origin in source coordinates; its z component
and every receiver sample's source-frame z must be positive. The plan owns its
dimensions, coordinate mapping and coefficients, so mutating the caller's
`WaveGeometry` afterwards never affects an existing plan, and plans can be used
interleaved.

Arrays are row-major `j*nx+i` of `std::complex<double>`; the source is always a
complex field and is never converted to intensity before propagation:

```cpp
auto y        = plan.forward(u);                  // target complex field
auto u_back   = plan.adjoint(v);                  // source-space adjoint
auto grad     = plan.phase_gradient(amp, phase, target_intensity);
grad.loss;                                         // 0.5*sum(|y|^2 - t)^2
grad.gradient;                                     // exact d loss / d phase
```

The phase gradient is the derivative of the discrete loss for the same stored
propagation (the residual field is pulled back through the production
adjoint); it is never estimated by perturbing parameters. Outputs are raw
`double` values with no clamping, and negative gradients are returned as
negative numbers. Invalid sizes, non-finite values, bad rotations, negative
amplitudes and negative target intensities throw `std::invalid_argument`.

Cost grows with the FFT work of each grid plus one resampling pass over the
receiver nodes; there is no per-pixel full-frequency sum and no dense
propagation matrix is stored.

### Displaying the measured intensity

```cpp
WaveReceiver receiver(plan, source, source_origin, source_axes);
Vec3 color = get_wave_color(ray, spheres, lights, receiver);
```

`WaveReceiver` is a finite, two-sided, opaque rectangle at the plan's receiver
pose. It computes the target intensity (`|forward(source)|^2`) once and stores
intensities (never interpolated complex amplitudes); camera pixels bilinearly
sample that intensity and display `I/(1+I)` as gray on both sides. Rays first
resolve the legacy sphere/ground winner with the original strict
`sphere_t < ground_t` rule (an exact tie is ground), and the receiver only
overrides it at a strictly nearer hit, so a sphere in front of the sheet is
still shaded by the original direct-lighting path and points outside the
rectangle show the ordinary scene. The new mode rejects reflective spheres and
requires every light radius to be zero; the unmodified `get_color` path keeps
all old materials and mirror behavior.

### Demo and tests

```sh
examples/tilted_receiver <output_dir>   # writes 64x48 before.ppm/after.ppm + fit.txt
bash task_support/run.sh target         # builds everything, runs the three test
                                        # groups, the demo and the legacy baseline
```

The demo builds non-parallel source and receiver grids, an asymmetric
amplitude and a target intensity produced by a separate phase map, then fits a
different starting phase with backtracking gradient descent using the
production `phase_gradient`. `fit.txt` contains only the initial and final
untone-mapped losses.

## Sample

![image](resources/output.png)

## Features

- Implemented in C++20
- Ray tracing with reflections and specular highlights
- Soft shadows for more realistic lighting
- Checkerboard ground plane
- Multiple spheres and light sources
- Progress spinner with completion percentage, elapsed time, and ETA
- Multithreaded rendering using OpenMP

## Prerequisites

To build and run this project, you need:

- A C++20 compliant compiler (e.g., GCC 10+, Clang 10+, or MSVC 2019+)
- OpenMP for parallel processing
- stb_image_write.h (included in the project)

## Getting Dependencies

1. **Compiler**: 
   - On Ubuntu/Debian: `sudo apt-get install g++-10`
   - On macOS with Homebrew: `brew install gcc`
   - On Windows: Install the latest Visual Studio with C++ support

2. **OpenMP**:
   - On Ubuntu/Debian: It's usually included with GCC
   - On macOS: It's included with GCC from Homebrew
   - On Windows: It's included with Visual Studio

3. **stb_image_write.h**:
   This single-file library is already included in the project. However, if you want to update it to the latest version, you can run:
   ```
   curl -O https://raw.githubusercontent.com/nothings/stb/master/stb_image_write.h
   ```
   Run this command in your project directory to download the latest version of the header file.

## Building the Project

1. All dependencies, including `stb_image_write.h`, are already in your project directory.

2. Compile the project using the following command:

   For GCC:
   ```
   g++-10 -std=c++20 -O3 -fopenmp raytracer.cpp -o raytracer
   ```

   For Clang:
   ```
   clang++ -std=c++20 -O3 -fopenmp raytracer.cpp -o raytracer
   ```

   For MSVC (in Developer Command Prompt):
   ```
   cl /std:c++20 /O2 /openmp raytracer.cpp
   ```

## Usage

Run the compiled program:

```
./raytracer [max_bounces]
```

- `max_bounces` (optional): Maximum number of light bounces for reflections (default: 10)

The program will start rendering the scene and display a progress spinner in the console. Once complete, it will save the rendered image as `output.png` in the same directory.

## Customization

You can customize the scene by modifying the `main` function in `raytracer.cpp`:

- Adjust the `width` and `height` variables to change the image resolution
- Modify the camera position and field of view
- Add, remove, or modify spheres in the `spheres` vector
- Adjust lighting by modifying the `lights` vector

## Contributing

Contributions to improve the raytracer or add new features are welcome. Please feel free to submit pull requests or open issues for bugs and feature requests.

## License

This project is open-source and available under the MIT License. See the LICENSE file for more details.

## Acknowledgments

- [stb](https://github.com/nothings/stb) for the `stb_image_write.h` library
- The raytracing community for providing educational resources on the topic
