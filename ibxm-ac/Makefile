
CC=gcc
CFLAGS=-std=c99 -pedantic -Wall -Og -I..

all: xm2wav

clean:
	rm -f xm2wav ibxm-sdl

xm2wav: xm2wav.c ibxm.c ibxm.h s3m_fm.c s3m_fm.h ../vendor/nuked-opl3/opl3.c ../vendor/nuked-opl3/opl3.h
	$(CC) $(CFLAGS) xm2wav.c ibxm.c s3m_fm.c ../vendor/nuked-opl3/opl3.c -o xm2wav

ibxm-sdl: sdlplayer.c patterndisplay.c patterndisplay.h topaz8.c ibxm.c ibxm.h s3m_fm.c s3m_fm.h ../vendor/nuked-opl3/opl3.c ../vendor/nuked-opl3/opl3.h
	$(CC) $(CFLAGS) sdlplayer.c patterndisplay.c topaz8.c ibxm.c s3m_fm.c ../vendor/nuked-opl3/opl3.c -o ibxm-sdl `sdl2-config --cflags --libs`
