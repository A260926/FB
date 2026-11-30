/*
Copyright (c) 2024. The YARA Authors. All Rights Reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
this list of conditions and the following disclaimer in the documentation and/or
other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its contributors
may be used to endorse or promote products derived from this software without
specific prior written permission.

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

// Internal interface for the streaming "contiguous" scan mode. The public
// entry point (yr_scanner_set_contiguous_mode) is declared in
// yara/scanner.h; everything here is private to libyara.

#ifndef YR_RE_STREAM_H
#define YR_RE_STREAM_H

#include <yara/error.h>
#include <yara/types.h>

// A compiled representation of one ASCII literal or ordinary regular
// expression that the streaming engine can advance one byte at a time. It is
// derived from the RE_AST produced by the real parser, so the original
// branch/repeat precedence is preserved. Programs are side data kept outside
// the rules arena, so the compiled-rules file format is unchanged; rules
// loaded from a file simply have no programs and cannot enable the mode.
typedef struct RS_PROGRAM RS_PROGRAM;

// Per-scanner engine state. Independent for every scanner even when they
// share the same YR_RULES.
typedef struct RS_STATE RS_STATE;

// Builds the streamable program for one freshly compiled (non-chained)
// string. "re_ast" is NULL for literal strings. A NULL *out_program (with
// ERROR_SUCCESS) means the string is outside the supported surface; enabling
// contiguous mode on rules containing such a string then fails explicitly.
int yr_re_stream_program_build(
    RE_AST* re_ast,
    YR_STRING* string,
    RS_PROGRAM** out_program);

void yr_re_stream_program_destroy(RS_PROGRAM* program);

// Takes ownership of the compiler-built per-string program array and binds it
// to the finalized rules. "blocked" marks rules whose conditions use features
// outside the supported surface (module imports or uintXX/intXX memory reads).
void yr_re_stream_attach_rules(
    YR_RULES* rules,
    RS_PROGRAM** programs,
    uint32_t num_programs,
    int blocked);

void yr_re_stream_forget_rules(YR_RULES* rules);

// Enables (max_states > 0) or disables (max_states == 0) contiguous mode.
// Must be called between scans; switching mode while a scan is suspended on
// ERROR_BLOCK_NOT_READY returns ERROR_INVALID_ARGUMENT and leaves the
// suspended session untouched.
int yr_re_stream_set_mode(YR_SCANNER* scanner, uint32_t max_states);

// True when the scanner currently has contiguous mode enabled.
int yr_re_stream_enabled(YR_SCANNER* scanner);

// Validates, before the first block is read, that the rules only use features
// the streaming engine supports. Unsupported combinations make enabling the
// mode fail with ERROR_INVALID_ARGUMENT instead of silently falling back.
int yr_re_stream_validate_rules(YR_RULES* rules, int scan_flags);

// Runs one scan over the iterator's blocks in streaming mode. Block ordering
// and address rules are enforced; ERROR_BLOCK_NOT_READY suspends the scan and
// is propagated without publishing any result or running the condition VM.
int yr_re_stream_scan_blocks(
    YR_SCANNER* scanner,
    YR_MEMORY_BLOCK_ITERATOR* iterator);

// Releases transient resources held by a suspended/active session after a
// permanent error, leaving the scanner usable for legacy scans. Also used by
// yr_scanner_destroy.
void yr_re_stream_discard_session(RS_STATE* state);

// Frees the per-scanner engine state entirely.
void yr_re_stream_state_destroy(RS_STATE* state);

#endif
