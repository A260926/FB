/*
 *
 * honggfuzz - compiler instrumentation
 * -----------------------------------------
 *
 * Author: Robert Swiecki <swiecki@google.com>
 *
 * Copyright 2010-2018 by Google Inc. All Rights Reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License"); you may
 * not use this file except in compliance with the License. You may obtain
 * a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or
 * implied. See the License for the specific language governing
 * permissions and limitations under the License.
 *
 */

#ifndef _HF_LIBHFUZZ_INSTRUMENT_H_
#define _HF_LIBHFUZZ_INSTRUMENT_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "honggfuzz.h"

extern void     instrument8BitCountersCount(void);
extern void     instrumentResetLocalCovFeedback(void);
extern void     instrumentResetStackDepth(void);
extern void     instrumentCheckStackDepth(void);
extern unsigned instrumentThreadNo(void);
extern bool     instrumentUpdateCmpMap(uintptr_t addr, uint32_t v);
extern void     instrumentClearNewCov();
extern void     instrumentAddConstMem(const void* m, size_t len, bool check_if_ro);
extern void     instrumentAddConstStr(const char* s);
extern void     instrumentAddConstStrN(const char* s, size_t n);
extern bool     instrumentConstAvail();

/* Explicit-PC integer comparison hooks; argument types match the suffix. */
extern void hfuzz_trace_cmp1(uintptr_t pc, uint8_t arg1, uint8_t arg2);
extern void hfuzz_trace_cmp2(uintptr_t pc, uint16_t arg1, uint16_t arg2);
extern void hfuzz_trace_cmp4(uintptr_t pc, uint32_t arg1, uint32_t arg2);
extern void hfuzz_trace_cmp8(uintptr_t pc, uint64_t arg1, uint64_t arg2);

/*
 * Parent-side production merge of one finished run's local comparison profile
 * into the global history. Disabled mode returns 0; enabled mode returns the
 * hfCmpMerge() result (expanded-key count, 0 for a repeat, -1 on failure).
 */
extern int hfCmpFeedbackMerge(feedback_t* global, const feedback_t* local);

#endif /* ifdef _HF_LIBHFUZZ_INSTRUMENT_H_ */
