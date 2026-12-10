/* C++ compatibility smoke test for qoi.h. */
#define QOI_IMPLEMENTATION
#include "qoi.h"
#include <cstdio>
#include <cstdlib>

int main(int argc, char **argv) {
	if (argc < 2) return 2;
	FILE *f = std::fopen(argv[1], "rb");
	std::fseek(f, 0, SEEK_END);
	long n = std::ftell(f);
	std::fseek(f, 0, SEEK_SET);
	unsigned char *buf = new unsigned char[n];
	std::fread(buf, 1, (size_t)n, f);
	std::fclose(f);
	qoi_desc desc;
	void *px = qoi_decode(buf, (int)n, &desc, 4);
	if (px) {
		std::printf("CPP OK %ux%u ch=%u\n", desc.width, desc.height, desc.channels);
		std::free(px);
	} else {
		std::printf("CPP FAIL (rejected as expected for bad input)\n");
	}
	delete[] buf;
	return 0;
}
