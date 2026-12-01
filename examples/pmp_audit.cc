// Offline PMP audit driver: reads a flat RV32 little-endian binary and writes a
// sparse W+X interval timeline. It never executes the input bytes.
#include "src/audit/pmp.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
int main(int argc, char** argv) {
	using namespace rv8audit;
	if (argc != 3) {
		std::fprintf(stderr, "usage: %s INPUT.bin OUTPUT.txt\n", argv[0]);
		return 1;
	}
	std::ifstream in(argv[1], std::ios::binary);
	if (!in) {
		std::fprintf(stderr, "cannot open %s\n", argv[1]);
		return 1;
	}
	std::vector<uint8_t> code((std::istreambuf_iterator<char>(in)),
	                          std::istreambuf_iterator<char>());
	if (!in.good() && !in.eof()) {
		std::fprintf(stderr, "read failure on %s\n", argv[1]);
		return 1;
	}

	State initial;
	const std::vector<Range> protected_firmware = {{0x1000, 0x1020}};
	const Report report = Analyze(code, initial, protected_firmware);

	std::ofstream out(argv[2]);
	if (!out) {
		std::fprintf(stderr, "cannot open %s\n", argv[2]);
		return 1;
	}
	out << "COMPLETE " << (report.complete ? 1 : 0) << "\n";
	if (!report.complete) {
		out.flush();
		return 2;
	}
	for (const CsrEvent& ev : report.events) {
		unsigned wx = 0;
		for (const Span& s : ev.spans)
			if ((s.permissions & 0x6) == 0x6) ++wx;
		out << "STEP " << ev.offset << " WX " << wx << "\n";
		for (const Span& s : ev.spans)
			if ((s.permissions & 0x6) == 0x6)
				out << "SPAN " << s.lo << ' ' << s.hi << ' ' << s.winner << "\n";
	}
	out.flush();
	if (!out) {
		std::fprintf(stderr, "write failure on %s\n", argv[2]);
		return 1;
	}
	return 0;
}
