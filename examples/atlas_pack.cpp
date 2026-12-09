// atlas_pack: packs a sprite list into fixed-size texture pages with MaxRectsBinPack (batch mode).
// Usage: atlas_pack <sprites.txt> [bssf|blsf|baf|bl|cp] [pageWidth pageHeight] [noflip]
// Sprite list: one "name width height" per line, '#' starts a comment.
#include "../MaxRectsBinPack.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace rbp;

int main(int argc, char **argv)
{
	if (argc < 2)
	{
		fprintf(stderr, "Usage: %s <sprites.txt> [bssf|blsf|baf|bl|cp] [pageWidth pageHeight] [noflip]\n", argv[0]);
		return 1;
	}
	MaxRectsBinPack::FreeRectChoiceHeuristic method = MaxRectsBinPack::RectBestShortSideFit;
	if (argc > 2)
	{
		const char *m = argv[2];
		if (!strcmp(m, "blsf")) method = MaxRectsBinPack::RectBestLongSideFit;
		else if (!strcmp(m, "baf")) method = MaxRectsBinPack::RectBestAreaFit;
		else if (!strcmp(m, "bl")) method = MaxRectsBinPack::RectBottomLeftRule;
		else if (!strcmp(m, "cp")) method = MaxRectsBinPack::RectContactPointRule;
	}
	int pageW = argc > 4 ? atoi(argv[3]) : 1024;
	int pageH = argc > 4 ? atoi(argv[4]) : 1024;
	bool flip = !(argc > 5 && !strcmp(argv[5], "noflip"));

	std::ifstream in(argv[1]);
	std::string line;
	std::vector<RectSize> rects;
	while (std::getline(in, line))
	{
		if (line.empty() || line[0] == '#') continue;
		std::istringstream ss(line);
		std::string name; RectSize r;
		if (ss >> name >> r.width >> r.height) rects.push_back(r);
	}
	printf("%zu sprites, page %dx%d%s\n", rects.size(), pageW, pageH, flip ? "" : " (no rotation)");

	unsigned long long checksum = 1469598103934665603ULL;
	auto t0 = std::chrono::steady_clock::now();
	int page = 0;
	while (!rects.empty())
	{
		MaxRectsBinPack bin(pageW, pageH, flip);
		std::vector<Rect> placed;
		size_t before = rects.size();
		auto p0 = std::chrono::steady_clock::now();
		bin.Insert(rects, placed, method);
		double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - p0).count();
		if (placed.empty())
		{
			printf("%zu sprites do not fit on an empty page\n", before);
			break;
		}
		for (size_t i = 0; i < placed.size(); ++i)
		{
			const Rect &r = placed[i];
			unsigned long long v[4] = { (unsigned long long)r.x, (unsigned long long)r.y, (unsigned long long)r.width, (unsigned long long)r.height };
			for (int k = 0; k < 4; ++k) { checksum ^= v[k]; checksum *= 1099511628211ULL; }
		}
		printf("page %d: %zu sprites, occupancy %.2f%%, %.1f ms\n", page, placed.size(), bin.Occupancy() * 100.0, ms);
		++page;
	}
	double total = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
	printf("pages: %d  layout checksum: %016llx  pack time: %.3f s\n", page, checksum, total);
	return 0;
}
