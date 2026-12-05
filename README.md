# openNURBS

[![Discourse users](https://img.shields.io/discourse/https/discourse.mcneel.com/users.svg)](https://discourse.mcneel.com/c/opennurbs)

The openNURBS Initiative provides CAD, CAM, CAE, and computer graphics software developers the tools to accurately transfer 3D geometry between applications.

The openNURBS Toolkit consists of C++ source code for a library that will read and write openNURBS 3D model files (_.3dm_). More than 400 software development teams and applications, including [_Rhinoceros®_](https://rhino3d.com), exchange 3D models using the openNURBS file format. Additionally, the Toolkit provides NURBS evaluation tools and elementary geometric and 3D view manipulation tools as well as including source code for several example programs.

For more information, see ["What is openNURBS?"](https://developer.rhino3d.com/guides/opennurbs/what-is-opennurbs).

## Getting started

1. Clone this repository.
2. Open opennurbs_public.sln, select the platform and configuration, and rebuild all.
3. Create your C++ project that will use opennurbs.
4. In your project's stdafx.h, put the following lines:

    ```cpp
    // defining OPENNURBS_PUBLIC_INSTALL_DIR enables automatic linking using pragmas
    #define OPENNURBS_PUBLIC_INSTALL_DIR "<MY_INSTALLPATH>"
    // uncomment the next line if you want to use opennurbs as a DLL
    //#define OPENNURBS_IMPORTS
    #include "<MY_INSTALLPATH>/opennurbs_public.h"
    ```
    Replace `<MY_INSTALLPATH>` with the full path where you installed opennurbs using forward slashes as directory separators.

Please see ["Getting started"](https://developer.rhino3d.com/guides/opennurbs/getting-started/) for more information about openNURBS including supported compilers, build instructions, and a description of the examples.

There's also a collection of [example 3dm files](example_files/) available for testing.

## Curved cage mesh binding

`opennurbs_curvedcage.h` adds `ON_CurvedCageBinding`, which binds a
render mesh to an already curved (non-parallelepiped) tensor product
Bezier cage without first fitting the model into a box.

```cpp
ON_CurvedCageBinding binding;
ON_CurvedCageBinding::Options options;     // work budget + tolerances
ON_CurvedCageBinding::Status status =
    binding.Bind(rest_cage, rest_mesh, options);
if (status != ON_CurvedCageBinding::Status::Success) { /* handle */ }

ON_3dPoint q;
binding.Parameter(vertex_index, q);        // read the stored parameter

ON_Mesh deformed;                           // independent new mesh
if (!binding.Apply(target_cage, deformed)) { /* singular target, etc. */ }
```

`Bind` certifies over the whole unit cube that each render vertex has
exactly one non-singular interior preimage of the rest cage, using
conservative interval subdivision and Krawczyk/Newton-Moore uniqueness
tests rather than local Newton or fixed sampling.  `NoPreimage`,
`MultiplePreimages`, `Singular`, `Undetermined` (budget or numerical
envelope exhausted) and `InvalidInput` are reported separately; a
failed `Bind` keeps the previous binding.  Repeated `Apply` calls
always restart from the stored rest parameters and differentials, so
errors never accumulate.  The binding owns its own copy of the rest
cage and mesh.

The standalone program `examples/curvedcage_demo.cpp` takes one output
path, binds the fixed fixture mesh, applies the target cage and writes
a version 80 `.3dm` containing exactly the deformed mesh:

```sh
cage_demo curvedcage.3dm
```

The task build and the `inverse`, `differential` and `mesh` contract
groups run through `bash task_support/run.sh target`.

## Questions?

For technical support, please head over to [Discourse](https://discourse.mcneel.com/category/opennurbs).
