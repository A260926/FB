/*
 * slice_workers.h
 * Copyright (C) 2026 The libmpeg2 contributors
 *
 * This file is part of mpeg2dec, a free MPEG-2 video stream decoder.
 * See http://libmpeg2.sourceforge.net/ for updates.
 *
 * mpeg2dec is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * mpeg2dec is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#ifndef LIBMPEG2_SLICE_WORKERS_H
#define LIBMPEG2_SLICE_WORKERS_H

#include "attributes.h"
#include "mpeg2_internal.h"

/* Called once from mpeg2_init() before mpeg2_reset(). */
void sw_decoder_init (mpeg2dec_t * mpeg2dec);

/* Called from mpeg2_reset(): every running/queued slice task is drained
 * and discarded; the worker pool (if any) is kept and its configuration
 * survives. A full reset additionally re-opens the configuration window. */
void sw_on_reset (mpeg2dec_t * mpeg2dec, int full_reset);

/* Called from mpeg2_close() before the decoder buffers are freed: stops
 * and joins all worker threads. */
void sw_on_close (mpeg2dec_t * mpeg2dec);

/* Called from mpeg2_header_slice_start() after the picture output setup
 * (convert start, fbuf configuration) is complete. Resets the per-picture
 * publish cursor and decides whether this picture uses the parallel path. */
void sw_picture_start (mpeg2dec_t * mpeg2dec);

/* Dispatch one fully assembled slice chunk. With no pool (or an
 * unsupported picture) this runs mpeg2_slice() inline on the calling
 * thread, exactly like the original code. Otherwise the whole assembled
 * chunk (chunk_start .. decoder.chunk_ptr) is copied into a task-private
 * buffer and handed to the pool. */
void sw_slice_dispatch (mpeg2dec_t * mpeg2dec, int code,
			const uint8_t * chunk);

/* Called when the slice loop has processed the last slice of a picture.
 * Waits for all of the picture's tasks and performs the ordered
 * convert-copy publishing on the calling (parse) thread. */
void sw_picture_finish (mpeg2dec_t * mpeg2dec);

#endif /* LIBMPEG2_SLICE_WORKERS_H */
