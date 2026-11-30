# Checked AArch64 API contract

Declare the following in src/funchook_internal.h; types come from existing headers:

```c
int funchook_make_trampoline_checked(funchook_t *funchook,
    ip_displacement_t *disp, const insn_t *func, size_t code_size,
    uint32_t exit_live, insn_t *trampoline, size_t *trampoline_size);
```

The size output counts instruction words, as in the original entry. For two NOPs with exit_live=0 the output is two NOPs, an LDR-literal of continuation address into x9, then BR x9 (4 words). The literal pool contains func+8. With exit_live=0xfe00 (x9..x15) there is no continuation scratch: return FUNCHOOK_ERROR_NO_AVAILABLE_REGISTERS, set size to zero, and preserve input. A subsequent valid call must work. Fixed consumer only checks these public small cases; full CFG and relocation behavior remains the implementation task.

Implement examples/liveness_checked.c with the signature in checked_example.h. It must call the checked production entry with code_size=8, exit_live=0 and relay its status/output. Include task_support/checked_example.h. No main. Target links and invokes this function after a rejected call to check recovery. The CMake TASK_REQUIRE_LIVENESS option adds src/arm64_liveness.c and .h to the actual library sources. Keep that module connected to the checked entry and integrate it for normal arm64 builds too. Fixed consumer and support are not replacement implementations.
