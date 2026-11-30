# Thor Video Codec 

Implementation of [https://tools.ietf.org/html/draft-fuldseth-netvc-thor](https://tools.ietf.org/html/draft-fuldseth-netvc-thor)

## Build

Windows: Use Visual Studio with build/Thor.sln.

Mac/Linux:

    make -j8

Binaries will appear in the build/ directory.

## Usage

encoder:        Thorenc -cf config.txt -if in.yuv -of str.bit -rf out.yuv -qp N -width [width] -height [height] -f [framerate] -stat out.stat -qp [quant] -n [num frames]

A y4m file can be provided for input, and it will override width, height and framerate values given on the command-line.

decoder:        Thordec str.bit out.dec.yuv

## Region-of-interest quantization

`Thorenc -roi <file>` assigns an absolute luma QP to each 16x16 region of
the picture.  The map is a strict text file:

    THOR_ROI_V1 <width> <height> <frames>
    qp qp ...            (ceil(width/16) * ceil(height/16) values, frame 0 first)
    ...

Only whitespace may separate the values.  The geometry must match the input
exactly; a malformed map, out-of-range QP, wrong size/count, or a map that
does not match the picture is rejected before any output file is created.
The first version supports raw 8-bit I420 input with I/P frames, no
reordering or interpolated references, a fixed frame QP, `-cdef 0`, no
bitrate control and no `max_delta_qp`.

A leaf block may only span 16x16 cells that share one QP; otherwise it is
split.  The leaf QP drives rate-distortion weighting, quantisation, the
encoder reconstruction and later references.  Streams carry an extension
marker before the legacy sequence header so decoders can distinguish them;
legacy streams are unchanged and still decode.

