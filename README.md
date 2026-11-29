Mini MP4
==========

[![Build Status](https://travis-ci.org/lieff/minimp4.svg)](https://travis-ci.org/lieff/minimp4)

Easy embeddable MP4 mux/demux library.

## Usage
#### Muxing

Muxing can be done using 3 modes.
Default mode uses one big mdat chunk:

![default](images/mux_mode_default.png?raw=true)

This is most efficient mode, but disadvantage is that we need go back and patch mdat chunk size.
This can be a problem in some cases, for example if stream transfered over network.
To workaround this sequential mode is used:

![default](images/mux_mode_sequential.png?raw=true)

This mode do not make any backwards seek.
And last mode is fragmented aka fMP4.

![default](images/mux_mode_fragmented.png?raw=true)

This mode stores track information first and spreads indexes across all stream, so decoding can start before whole stream available.
This mode is sequential too and usually used by browsers and HLS streaming.

## Bindings

 * https://github.com/darkskygit/minimp4.rs - rust bindings

## Streaming fragmented MP4

`mp4d_stream.h` provides a push-style demuxer for fragmented MP4 (an
`ftyp`/`moov` initialization segment containing `mvex`/`trex`, followed by
consecutive `moof`/`mdat` pairs). Instead of buffering the whole file behind
a seekable reader, you feed arbitrary byte chunks - even ones split inside a
box header or a sample - and each complete sample is delivered to a callback
as soon as its bytes arrive, before EOF. Only the init configuration, the
current `moof` description and one in-flight sample are ever retained; no
allocation scales with total media length.

```c
#include "mp4d_stream.h"

static int on_sample(const MP4D_stream_sample_t *s,
                     const unsigned char *payload, void *token)
{
    /* payload is borrowed: valid only for this call */
    (void)token;
    process(s->track_id, s->dts, s->pts, s->duration, s->flags,
            payload, s->size);
    return 0;   /* nonzero fails the stream permanently */
}

void consume(const void *chunk, size_t bytes)
{
    MP4D_stream_t *st = MP4D_stream_open(16 * 1024 * 1024, on_sample, NULL);
    /* feed chunks of any size, in any number of calls */
    MP4D_stream_feed(st, chunk, bytes);
    MP4D_stream_finish(st);   /* reports half box/moof/sample or missing mdat */
    MP4D_stream_close(st);
}
```

`examples/mp4frag.c` reads a fragmented MP4 from stdin and prints one line per
sample (`track_id timescale dts pts duration size flags payload-hex`,
space-separated, no header), flushing after every line so a producer feeding a
pipe sees output before closing it:

```sh
./mp4frag < fragment.mp4
# 1 90000 0 0 3000 6 33554432 000000026580
```

## Interesting links

 * https://github.com/aspt/mp4
 * https://github.com/l30nnguyen/minimum_mp4_muxer
 * https://github.com/DolbyLaboratories/dlb_mp4demux
 * https://github.com/DolbyLaboratories/dlb_mp4base
 * https://github.com/ireader/media-server/tree/master/libmov
 * https://github.com/wlanjie/mp4
 * https://github.com/MPEGGroup/isobmff
 * http://www.itscj.ipsj.or.jp/sc29/open/29view/29n7644t.doc
 * http://atomicparsley.sourceforge.net/mpeg-4files.html
 * http://cpansearch.perl.org/src/JHAR/MP4-Info-1.12/Info.pm
 * https://developer.apple.com/library/archive/documentation/QuickTime/QTFF/QTFFPreface/qtffPreface.html
 * http://xhelmboyx.tripod.com/formats/mp4-layout.txt
