/*

Copyright (c) 2021, Dominic Szablewski - https://phoboslab.org
SPDX-License-Identifier: MIT


Command line tool to check that .qoi files decode

Compile with:
	gcc qoicheck.c -std=c99 -O3 -o qoicheck

Usage:
	qoicheck file.qoi [more.qoi ...]

Prints the decoded size and channel count for each file. Exits with 1 if any
file could not be decoded.

*/


#define QOI_IMPLEMENTATION
#include "qoi.h"
#include <stdio.h>

int main(int argc, char **argv) {
	int i, failed = 0;

	if (argc < 2) {
		puts("Usage: qoicheck <infile> [infile ...]");
		return 1;
	}

	for (i = 1; i < argc; i++) {
		qoi_desc desc;
		unsigned char *pixels = (unsigned char *)qoi_read(argv[i], &desc, 0);
		if (pixels == NULL) {
			printf("%s: couldn't decode\n", argv[i]);
			failed = 1;
			continue;
		}
		printf("%s: %ux%u, %d channels\n", argv[i], desc.width, desc.height, desc.channels);
		QOI_FREE(pixels);
	}
	return failed;
}
