/*
 * Copyright (C) 2026 Intel Corporation
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 *  * Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 *  * Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *  * Neither the name of Intel Corporation nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

#include "pt-stream.h"

#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
	/* A minimal trace: a PSB followed by PSBEND.
	 *
	 * Tracing is disabled, so PSB+ reports a single disabled status update
	 * event with a suppressed IP.
	 */
	uint8_t bytes[] = {
		0x02, 0x82, 0x02, 0x82, 0x02, 0x82, 0x02, 0x82,
		0x02, 0x82, 0x02, 0x82, 0x02, 0x82, 0x02, 0x82,
		0x02, 0x23
	};
	struct pt_config config;
	struct pt_stream_decoder *decoder;
	struct pt_event event;
	struct pt_stream_stats stats;
	size_t used, produced;
	int status;

	pt_config_init(&config);

	decoder = pt_stream_alloc(&config);
	assert(decoder);

	status = pt_stream_step(decoder, bytes, sizeof(bytes), 1, &used,
				&event, 1, &produced);
	assert(status == pt_stream_done);
	assert(used == sizeof(bytes));
	assert(produced == 1);
	assert(event.type == ptev_disabled);
	assert(event.status_update);
	assert(event.ip_suppressed);

	assert(pt_stream_get_stats(decoder, &stats) == 0);
	assert(stats.committed_packets == 2);
	assert(stats.emitted_events == 1);

	assert(pt_stream_reset(decoder) == 0);
	pt_stream_free(decoder);

	printf("PT_STREAM_DEMO events=1\n");
	return 0;
}
