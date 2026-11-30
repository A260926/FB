// Runtime support for chibicc's -fstack-object-check mode.
//
// The compiler emits, around every real memory access to a fixed-size
// automatic object, a call to chibi_stack_guard_check() that runs before
// the machine loads or stores the bytes. Each function that owns such
// objects registers its frame in its prologue and unregisters it in its
// epilogue.
//
// This runtime is deliberately tiny and allocation-free: the compiler
// emits the descriptors into read-only sections, so registering only
// links a stack frame into a singly linked list and never calls malloc.
//
// Scope: single-threaded programs with ordinary function calls and
// returns. Heap and global objects, pointers into frames that already
// returned, and accesses inside uninstrumented library code are not
// tracked.
#include "stack_guard.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

// The registry is a singly linked list of frame records. Each record lives
// in the registering function's own stack frame (the compiler reserves
// CHIBI_STACK_GUARD_NODE_SIZE bytes and passes the address), so recursion
// and deep call chains need no heap and have no fixed depth limit.
static struct chibi_stack_guard_node *top_frame;
static unsigned long check_count;
static unsigned long frame_count;

void chibi_stack_guard_register(const struct chibi_stack_guard_function *fn,
                                void *base, void *node) {
  struct chibi_stack_guard_node *n = node;
  n->next = top_frame;
  n->fn = fn;
  n->base = base;
  top_frame = n;
  frame_count++;
}

void chibi_stack_guard_unregister(void) {
  if (!top_frame)
    return;
  top_frame = top_frame->next;
  frame_count--;
}

unsigned long chibi_stack_guard_checks(void) {
  return check_count;
}

unsigned long chibi_stack_guard_active_frames(void) {
  return frame_count;
}

// True if the range [addr, addr + width) lies entirely inside the object.
// The arithmetic is overflow-safe: a range that wraps around the address
// space can never be contained.
static int range_inside(uintptr_t addr, uintptr_t width,
                        uintptr_t obj_begin, uintptr_t obj_end) {
  uintptr_t end = addr + width;
  if (end < addr)
    return 0;
  return obj_begin <= addr && end <= obj_end;
}

// Attribute an invalid range to an object. Objects are considered in
// increasing address order. A range that starts inside an object belongs
// to that object. A range that starts in a redzone belongs to the object
// immediately preceding the redzone, i.e. the object with the highest end
// at or below the start address. A range that starts below every object
// belongs to the first (lowest-address) object. Frames are examined from
// the newest outwards by the caller.
static const struct chibi_stack_guard_object *
find_owner(struct chibi_stack_guard_node *frame, uintptr_t addr) {
  const struct chibi_stack_guard_function *fn = frame->fn;
  const struct chibi_stack_guard_object *prev = NULL;
  const struct chibi_stack_guard_object *first = NULL;
  uintptr_t prev_end = 0;
  uintptr_t first_begin = 0;

  for (int i = 0; i < fn->nobjs; i++) {
    const struct chibi_stack_guard_object *obj = fn->objs[i];
    uintptr_t begin = (uintptr_t)frame->base - (uintptr_t)obj->offset;
    uintptr_t end = begin + (uintptr_t)obj->size;

    if (begin <= addr && addr < end)
      return obj;

    if (end <= addr && (!prev || end > prev_end)) {
      prev = obj;
      prev_end = end;
    }
    if (!first || begin < first_begin) {
      first = obj;
      first_begin = begin;
    }
  }

  return prev ? prev : first;
}

void chibi_stack_guard_check(void *addr, unsigned long width, int is_write,
                             int line) {
  check_count++;

  uintptr_t a = (uintptr_t)addr;
  uintptr_t w = (uintptr_t)width;

  for (struct chibi_stack_guard_node *frame = top_frame; frame; frame = frame->next) {
    const struct chibi_stack_guard_function *fn = frame->fn;

    // The protected region holds the objects and their redzones. The
    // compiler's temporaries and parameter slots live below it; a range
    // that reaches one of those is not ours to judge.
    uintptr_t region_begin = (uintptr_t)frame->base - (uintptr_t)fn->region;
    uintptr_t region_end = (uintptr_t)frame->base;

    for (int i = 0; i < fn->nobjs; i++) {
      const struct chibi_stack_guard_object *obj = fn->objs[i];
      uintptr_t begin = (uintptr_t)frame->base - (uintptr_t)obj->offset;
      uintptr_t end = begin + (uintptr_t)obj->size;
      if (range_inside(a, w, begin, end))
        return;
    }

    if (a >= region_begin && a < region_end) {
      const struct chibi_stack_guard_object *obj = find_owner(frame, a);
      if (obj) {
        // `line` is the source line of the failing access as recorded by
        // the compiler at the call site. The object, its declaring
        // function and its width all come from the registered descriptor.
        fprintf(stderr,
                "STACK_OBJECT_ERROR access=%s width=%lu object=%s"
                " function=%s line=%d\n",
                is_write ? "WRITE" : "READ", width, obj->name,
                fn->name, line > 0 ? line : obj->line);
        exit(86);
      }
    }
  }

  // Outside every registered frame's protected region: keep the old
  // behavior. This lets the program access heap, globals, its own
  // compiler temporaries and memory owned by uninstrumented callers.
}
