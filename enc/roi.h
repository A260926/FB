/*
Copyright (c) 2015, Cisco Systems
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

* Redistributions of source code must retain the above copyright notice, this
  list of conditions and the following disclaimer.

* Redistributions in binary form must reproduce the above copyright notice, this
  list of conditions and the following disclaimer in the documentation and/or
  other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

#if !defined(_ROI_H_)
#define _ROI_H_

/* Region-of-interest quantization map.
 *
 * The map file is a strict text file:
 *
 *   THOR_ROI_V1 <width> <height> <frames>
 *   qp qp ... (ceil(width/16)*ceil(height/16) values per frame, frame 0 first)
 *   ...
 *
 * All QP values are absolute luma QP values in the range 0..51.  Only
 * whitespace may separate the values; anything else is an error.
 */

typedef struct thor_roi thor_roi_t;

/* Load and validate a ROI map for the given picture geometry.  On success
 * returns 0 and stores the allocated map in *roi.  On failure returns a
 * negative value and stores NULL in *roi. */
int thor_roi_load(const char *path, int width, int height, int frames, thor_roi_t **roi);

/* Return the luma QP for the given frame and 16x16 cell.  Returns -1 for any
 * out-of-range index (including a NULL map). */
int thor_roi_qp(const thor_roi_t *roi, int frame, int cell_x, int cell_y);

/* Number of 16x16 cells in the horizontal / vertical direction. */
int thor_roi_cells_x(const thor_roi_t *roi);
int thor_roi_cells_y(const thor_roi_t *roi);
int thor_roi_frames(const thor_roi_t *roi);

void thor_roi_free(thor_roi_t *roi);

#endif
