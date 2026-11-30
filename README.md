# tlsf
Two-Level Segregated Fit memory allocator implementation.
Written by Matthew Conte (matt@baisoku.org).
Released under the BSD license.

Features
--------
  * O(1) cost for malloc, free, realloc, memalign
  * Extremely low overhead per allocation (4 bytes)
  * Low overhead per TLSF management of pools (~3kB)
  * Low fragmentation
  * Compiles to only a few kB of code and data
  * Support for adding and removing memory pool regions on the fly

Caveats
-------
  * Currently, assumes architecture can make 4-byte aligned accesses
  * Not designed to be thread safe; the user must provide this

Optional AddressSanitizer mode (TLSF_ASAN)
------------------------------------------
The allocator can be built with an optional AddressSanitizer integration,
selected at compile time:

  * `TLSF_ASAN=0` (the default): the original block layout, allocation
    behaviour and public ABI are preserved, and the translation unit has no
    AddressSanitizer symbol dependency. It builds with or without a
    sanitizer enabled.
  * `TLSF_ASAN=1`: both the library and every caller must be compiled with
    the compiler's AddressSanitizer (`-fsanitize=address`). The interface
    header and runtime ship with the compiler, so no extra library is used.
    Enabling the switch without sanitizer support produces a deliberate
    compile-time error.

When enabled, the bytes returned by `tlsf_malloc`/`tlsf_memalign` are exactly
the requested region:

  * only the requested bytes are addressable; an at-least-8-byte poisoned
    redzone follows each live object, and alignment gaps (including the
    leading prefix trimmed by `tlsf_memalign`) stay poisoned;
  * after `tlsf_free` every byte of the former request is inaccessible,
    including the first words that the free list borrows;
  * `size_t tlsf_requested_size(const void *ptr)` returns the original
    request length of a live object (0 for NULL). It is not an invalid-pointer
    checker and only recognizes pointers handed out by this allocator.

The free-list links still borrow a free block's user body (no out-of-band
free nodes, no system allocation, no full-heap scan, and no work proportional
to the number of live objects on the common allocate/free path). The allocator
keeps the whole body poisoned and opens only short, local shadow windows
around the exact link word it is about to read or write, restoring the poison
immediately afterwards; the sanitizer is never disabled for the allocator.
`realloc` updates the real request boundary on in-place grow/shrink and on
relocation, copies only the smaller of the two request lengths, and on failure
leaves the original object's contents, request length and accessibility
intact. Zero-length requests keep the original malloc(0)/free contract.

The mode adds in-band per-block management storage (a 24-byte header on
64-bit, 12 bytes on 32-bit) plus the redzone, so blocks are larger than in the
default build. Unallocated pool space is protected while a pool is installed;
`tlsf_remove_pool` and `tlsf_destroy` restore ordinary accessibility of the
managed storage. `tlsf_check`, `tlsf_check_pool`, `tlsf_walk_pool` (which does
not expose free bodies to its callback) and `tlsf_block_size` on live objects
continue to work.

Scope and responsibilities:

  * As with the base allocator this mode is single-threaded and assumes
    synchronous, non-reentrant calls; external locking is still required.
  * The caller must have finished using every live object in a pool before
    removing that pool or destroying the TLSF instance. Removing a pool only
    restores the accessibility of its backing memory; it does not retire
    outstanding pointers.

See `examples/asan_pool.c` for a small demonstration.

Notes
-----
This code was based on the TLSF 1.4 spec and documentation found at:

	http://www.gii.upv.es/tlsf/main/docs

It also leverages the TLSF 2.0 improvement to shrink the per-block overhead from 8 to 4 bytes.

History
-------
2016/04/10 - v3.1
  * Code moved to github
  * tlsfbits.h rolled into tlsf.c
  * License changed to BSD

2014/02/08 - v3.0
  * This version is based on improvements from 3DInteractive GmbH
  * Interface changed to allow more than one memory pool
  * Separated pool handling from control structure (adding, removing, debugging)
  * Control structure and pools can still be constructed in the same memory block
  * Memory blocks for control structure and pools are checked for alignment
  * Added functions to retrieve control structure size, alignment size, min and max block size, overhead of pool structure, and overhead of a single allocation
  * Minimal Pool size is tlsf_block_size_min() + tlsf_pool_overhead()
  * Pool must be empty when it is removed, in order to allow O(1) removal

2011/10/20 - v2.0
  * 64-bit support
  * More compiler intrinsics for ffs/fls
  * ffs/fls verification during TLSF creation in debug builds

2008/04/04 - v1.9
  * Add tlsf_heap_check, a heap integrity check
  * Support a predefined tlsf_assert macro
  * Fix realloc case where block should shrink; if adjacent block is in use, execution would go down the slow path

2007/02/08 - v1.8
  * Fix for unnecessary reallocation in tlsf_realloc

2007/02/03 - v1.7
  * tlsf_heap_walk takes a callback
  * tlsf_realloc now returns NULL on failure
  * tlsf_memalign optimization for 4-byte alignment
  * Usage of size_t where appropriate

2006/11/21 - v1.6
  * ffs/fls broken out into tlsfbits.h
  * tlsf_overhead queries per-pool overhead

2006/11/07 - v1.5
  * Smart realloc implementation
  * Smart memalign implementation

2006/10/11 - v1.4
  * Add some ffs/fls implementations
  * Minor code footprint reduction

2006/09/14 - v1.3
  * Profiling indicates heavy use of blocks of size 1-128, so implement small block handling
  * Reduce pool overhead by about 1kb
  * Reduce minimum block size from 32 to 12 bytes
  * Realloc bug fix

2006/09/09 - v1.2
  * Add tlsf_block_size
  * Static assertion mechanism for invariants
  * Minor bugfixes 

2006/09/01 - v1.1
  * Add tlsf_realloc
  * Add tlsf_walk_heap

2006/08/25 - v1.0
  * First release
