# Makefile
# copyright 2013, Stefan Beller
# This file is also public domain.

OBJS = MaxRectsBinPackTest/BinPack.o  MaxRectsBinPack.o  Rect.o
CXX = g++
# If you want to compile it faster try these options (gcc only)
# CPPFLAGS = -march=native -mtune=native -Ofast -g -flto -Wall -Wextra
# LDFLAGS = -march=native -mtune=native -Ofast -g -flto -fwhole-program

all: $(OBJS)
	$(CXX) $(CPPFLAGS) $(LDFLAGS) $(OBJS) -o BinPackTest

atlas_pack: examples/atlas_pack.cpp MaxRectsBinPack.cpp Rect.cpp
	$(CXX) -O2 -std=c++11 -I. examples/atlas_pack.cpp MaxRectsBinPack.cpp Rect.cpp -o atlas_pack
