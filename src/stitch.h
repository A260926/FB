/*
    FLVMeta - FLV Metadata Editor

    Copyright (C) 2007-2026 Marc Noirot <marc.noirot AT gmail.com>

    This file is part of FLVMeta.

    FLVMeta is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 2 of the License, or
    (at your option) any later version.

    FLVMeta is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with FLVMeta; if not, write to the Free Software
    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
*/
#ifndef __STITCH_H__
#define __STITCH_H__

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/*
    Stitch the AVC-only FLV files listed in manifest into output_path,
    rewriting parameter set identifiers so the result carries a single
    merged AVCDecoderConfigurationRecord. The manifest holds one line per
    segment: an FLV path relative to the current directory, a tab, and the
    segment duration in milliseconds as a positive integer.

    The output is built in a temporary file and replaces output_path only
    after the whole process succeeds; an existing output is preserved on
    any error, and input files are never modified.

    Returns FLV_OK on success, an FLV_ERROR_* / flvmeta error code otherwise.
*/
int stitch_flv(const char * manifest_path, const char * output_path);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __STITCH_H__ */
