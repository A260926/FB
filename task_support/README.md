Run `sh task_support/run.sh` from the source root. The clips are small MPEG-2
elementary streams, 64×48 YUV420, eight pictures with I/P/B reordering.
`progressive.m2v` uses a progressive synthetic color test pattern.
`bff.m2v` uses two visibly distinct patterns on alternating rows of
each component and was encoded bottom-field-first.

The script builds the upstream `mpeg2dec` example and compares its
ordinary decode and built-in deinterlacing output. The progressive
clip must be identical with either setting. For the interlaced clip
the script reports how many complete rows match in each parity.
