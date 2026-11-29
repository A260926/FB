CC = cc
CFLAGS = -std=c99 -O1 -I. -D$(TASK_DIGITS)
SOURCES := $(wildcard mp_*.c s_*.c)
OBJDIR := .task-build/$(TASK_DIGITS)
OBJECTS := $(patsubst %.c,$(OBJDIR)/%.o,$(SOURCES))
$(OBJDIR)/libtommath.a: $(OBJECTS)
	$(AR) rcs $@ $(OBJECTS)
$(OBJDIR)/%.o: %.c tommath.h tommath_private.h tommath_class.h tommath_superclass.h $(wildcard *.h)
	@mkdir -p $(OBJDIR)
	$(CC) $(CFLAGS) -c $< -o $@
