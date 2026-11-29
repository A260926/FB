#ifndef PT_STREAM_H
#define PT_STREAM_H
#include "intel-pt.h"
#include <stddef.h>
struct pt_stream_decoder;
enum pt_stream_status { pt_stream_more=0,pt_stream_output_full=1,pt_stream_done=2 };
struct pt_stream_stats {uint64_t accepted_bytes,committed_packets,emitted_events;size_t retained_raw,peak_retained_raw;};
struct pt_stream_decoder *pt_stream_alloc(const struct pt_config*);
void pt_stream_free(struct pt_stream_decoder*);
int pt_stream_reset(struct pt_stream_decoder*);
int pt_stream_step(struct pt_stream_decoder*,const uint8_t*,size_t,int,size_t*,struct pt_event*,size_t,size_t*);
int pt_stream_get_stats(const struct pt_stream_decoder*,struct pt_stream_stats*);
#endif
