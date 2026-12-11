BUILD   = serial
MODEL   = -D_D3Q19_
TARGET  =
CC      = gcc
CFLAGS  = -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
AR      = ar
ARFLAGS = -cru
LDFLAGS = -fsanitize=address,undefined
LAUNCH_MPIRUN_CMD =
