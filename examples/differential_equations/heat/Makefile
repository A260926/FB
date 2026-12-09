# Makefile
# GNU makefile for the explicit heat-equation example using MMSP

incdir = ../../../include

compiler = g++
flags = -O2 -Wall -I $(incdir)
sanflags = -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -I $(incdir)

# clang checks some never-instantiated member templates in the MMSP headers
# eagerly; defer that like g++ does.
ifneq ($(shell $(compiler) --version 2>/dev/null | grep -c clang),0)
flags += -fdelayed-template-parsing
sanflags += -fdelayed-template-parsing
endif

heat: heat.cpp
	$(compiler) $(flags) $< -o $@ -lz

# same program built with AddressSanitizer + UndefinedBehaviorSanitizer
heat-san: heat.cpp
	$(compiler) $(sanflags) $< -o $@ -lz

clean:
	rm -f heat heat-san
