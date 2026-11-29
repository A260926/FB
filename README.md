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

## Isoparametric face splitting

`ON_SplitBrepFaceIso()` (declared in
[opennurbs_brep_isosplit.h](opennurbs_brep_isosplit.h)) splits one face of a
brep along a fixed-u or fixed-v isoparametric curve so that the connected
material regions on either side of the cut become independent faces that can
carry separate rendering materials.

### Supported input

* A valid, compact, oriented manifold brep with no singular edges and no
  periodic seams.
* The split face uses an `ON_NurbsSurface` whose degrees are 1..3 in both
  directions, whose control weights are strictly positive, and whose knot
  vectors are clamped.
* Every 2d trimming curve involved, including all trims of every edge crossed
  by the cut, is a 2d `ON_LineCurve` whose boundary stays inside the face's
  valid parameter rectangle. Domains may be arbitrary increasing intervals.
* 3d edge curves may be rational and may be referenced through restricted or
  reversed `ON_CurveProxy` objects; the edge domain is never assumed to equal
  the underlying curve domain.
* Other faces and loop shapes are not restricted beyond the global brep
  requirements.

### Behavior and guarantees

* The result is a complete new brep; the source brep and the output arguments
  are untouched on failure, and `result` must not alias `source`.
* Holes are preserved rather than filled. A single side of the cut can yield
  several faces when the cut crosses holes or a concave outer boundary.
* Each new cut edge is an exact restriction of the surface's isoparametric
  curve (no fitting or polyline conversion) and is shared by two opposing
  trims on two distinct faces.
* Every original shared edge is partitioned by one ordered split table that is
  applied to all of its trims, including trims on other faces. Proxy direction
  and loop ordering are preserved.
* `ON_IsoSplitMap` reports complete, duplicate-free face and edge images and
  lists only the newly created cut edges.

A runnable demonstration that builds a concave, holed model, performs the
split and round-trips the result through a `.3dm` archive is provided in
[examples/iso_split.cpp](examples/iso_split.cpp).

## Questions?

For technical support, please head over to [Discourse](https://discourse.mcneel.com/category/opennurbs).
