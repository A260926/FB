# Stitching example

flvmeta can concatenate the AVC video of several FLV files without
re-encoding, provided the segments conform to the constraints documented in
the `--stitch` section of the manual (`man/flvmeta.1.md`).

The `task_assets/inputs.tsv` manifest shipped with the project lists two
400 ms segments:

    task_assets/red.flv	400
    task_assets/blue.flv	400

Build the project, then run:

    sh examples/stitch.sh

This invokes:

    flvmeta --stitch task_assets/inputs.tsv output.flv

and dumps the result. The output carries one merged
`AVCDecoderConfigurationRecord` and eight media access units (four per
segment), with the metadata keyframe index pointing at the two IDR tags.
