# Integer comparison profiles

Implement `libhfuzz/cmpfeedback.h` and `.c`. Define a complete C type `hf_cmp_profile` (caller can allocate it with `sizeof`); no process-local pointers in its shared-memory representation. Include only standard/POSIX facilities. API:

```c
void hfCmpInit(hf_cmp_profile *p);
bool hfCmpObserve(hf_cmp_profile *p, uintptr_t pc, unsigned width, uint64_t a, uint64_t b);
int hfCmpMerge(hf_cmp_profile *history, const hf_cmp_profile *sample);
bool hfCmpHas(const hf_cmp_profile *p, uintptr_t pc, unsigned width, unsigned bits, unsigned close);
bool hfCmpOverflow(const hf_cmp_profile *p);
```

width is bytes (1,2,4,8), operands are masked to that width. Set w=width*8, `bits=w-popcount(a xor b)`, `d=abs(a-b)` in the unsigned mathematical range, and `close=w-bit_length(d)` with bit_length(0)=0. A point dominates another if both coordinates are greater or equal. `Has` means at least one observed point dominates the requested pair, not that two different points separately dominate its coordinates. Unsupported width returns false and latches overflow/error, as does key-capacity overflow; a valid observation returns true even when dominated. Keys include every bit of PC and width, including PC zero. Support at least128 keys; document the actual fixed bound. Init requires exclusive access and clears all state, including overflow. Observe is thread-safe within the target process, does not allocate, and never changes a different key on collision.

Merge runs with exclusive history access and a quiescent sample, does not consume sample. Return the number of distinct keys whose attained region expanded, including newly seen keys; repeated merge returns0. If either profile is overflowed, or merging their key union exceeds capacity, return -1 and leave history byte-for-byte unchanged. A successful merge is a union of attainable regions; preserve nondominated tradeoffs. A sample and history must be distinct. Null/alias arguments may be rejected; document that case.

`honggfuzz.h`: add `hf_cmp_profile cmpProfile; bool cmpProfileEnabled;` to feedback_t. The local and global feedback objects are separate in enabled mode. Parent `run_t` must hold a mapped feedback_t pointer for perThreadCovFeedbackFd, initialize the profile and copy the global enabled flag before child execution, and unmap it on worker shutdown. Existing shared-memory creation alone only gives a file descriptor; it is not a parent-side profile pointer. Add explicit-PC entries to instrument.h, with argument types matching the suffix:

```c
void hfuzz_trace_cmp1(uintptr_t,uint8_t,uint8_t);
void hfuzz_trace_cmp2(uintptr_t,uint16_t,uint16_t);
void hfuzz_trace_cmp4(uintptr_t,uint32_t,uint32_t);
void hfuzz_trace_cmp8(uintptr_t,uint64_t,uint64_t);
```

They and sanitizer wrappers use the same implementation. In enabled mode collect into `localCovFeedback->cmpProfile`; global history is not changed by a target callback. `instrumentResetLocalCovFeedback` clears local profile but preserves its enable flag. The parent calls the following production function from `fuzz_perfFeedback`:

```c
int hfCmpFeedbackMerge(feedback_t *global, const feedback_t *local);
```

Declare it in instrument.h, implement it in cmpfeedback.c. Disabled mode returns0; enabled mode returns hfCmpMerge's result. The parent incorporates a positive result in its real corpus-admission condition and comparison progress, once per finished run; a negative result contributes no comparison novelty. Keep the existing mutex and other coverage signals. The normal timeout skip happens before the merge. The embedded profiles start zero-initialized, which must represent empty valid profiles. No change to unrelated dictionary or string-comparison scoring.

The seed supplies only complete selected upstream translation units plus support code; it does not build the platform process launcher. The target runner compiles fuzz.c and checks the actual merge call remains in that object, then links and executes the new profile module with the actual instrumentation runtime. It does not validate an entire honggfuzz executable.
