#ifndef HXCMOD_BANDLIMITED_H
#define HXCMOD_BANDLIMITED_H

#include "hxcmod.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Band-limited linear-sampling extension.
 *
 * hxcmod_set_bandlimited() lives in hxcmod_bandlimited.c, the three
 * hxc_bl_* entry points are consumed by hxcmod_fillbuffer().
 */
/*
 * Optional diagnostic frame probe.  It is called once per channel per output
 * interval, right after the tracker update and before the voice is advanced,
 * with the channel state that the interval starts from.  It is NULL by default
 * and exists so the test suite can capture the exact tracker timeline.
 */
typedef void (*hxcmod_frame_probe_fn)( modcontext * modctx, long long frame,
                                        int channel_index, const channel * cptr );
extern hxcmod_frame_probe_fn hxcmod_frame_probe;

int  hxcmod_set_bandlimited( modcontext * modctx, int enabled );

void hxc_bl_reset( modcontext * modctx );
void hxc_bl_on_load( modcontext * modctx );
void hxc_bl_on_unload( modcontext * modctx );
void hxc_bl_channel_frame( modcontext * modctx, int channel_index, channel * cptr );
void hxc_bl_output( modcontext * modctx, msample * outbuffer );

#ifdef __cplusplus
}
#endif

#endif /* HXCMOD_BANDLIMITED_H */
