// Runtime support for chibicc's -fstack-object-check mode.
//
// This header is shared by the compiler (for the descriptor layout it
// emits into assembly) and by the runtime itself. It is plain C11 with no
// dependency on any host sanitizer.
#ifndef CHIBI_STACK_GUARD_H
#define CHIBI_STACK_GUARD_H

// A protected object, as laid out in the generated assembly. `offset` is
// the distance from the frame base recorded at registration to the first
// byte of the object; the object occupies [base - offset, base - offset +
// size).
struct chibi_stack_guard_object {
  const char *name;
  int line;
  int size;
  int offset;
  int reserved;
};

// A function that owns protected objects. `base` is filled in at
// registration time by the generated prologue.
struct chibi_stack_guard_function {
  const char *name;
  const char *file;
  int nobjs;
  int region; // distance from the base to the bottom of the protected region
  const struct chibi_stack_guard_object *const *objs;
};

// A frame record. The compiler reserves CHIBI_STACK_GUARD_NODE_SIZE bytes
// for one of these in every function that owns protected objects and
// passes its address to chibi_stack_guard_register(). Registration fills
// the record in; unregistration pops it. Storing the record in the
// function's own frame makes nested and recursive activation unlimited and
// keeps the runtime allocation-free.
#define CHIBI_STACK_GUARD_NODE_SIZE 32
struct chibi_stack_guard_node {
  struct chibi_stack_guard_node *next;
  const struct chibi_stack_guard_function *fn;
  char *base;
};

// The compiler reserves exactly CHIBI_STACK_GUARD_NODE_SIZE bytes for one
// of these records in each guarded frame.
_Static_assert(sizeof(struct chibi_stack_guard_node) <= CHIBI_STACK_GUARD_NODE_SIZE,
               "stack guard node does not fit");

void chibi_stack_guard_register(const struct chibi_stack_guard_function *fn,
                                void *base, void *node);
void chibi_stack_guard_unregister(void);
void chibi_stack_guard_check(void *addr, unsigned long width, int is_write,
                             int line);

// Read-only statistics used by tests and fixed consumers.
unsigned long chibi_stack_guard_checks(void);
unsigned long chibi_stack_guard_active_frames(void);

#endif
