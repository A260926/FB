// Streaming decode check: decodes large vertex/index streams the way an asset loader does
// (straight into long-lived upload buffers), reports throughput and memory, and runs a
// small corruption sweep that verifies rejected streams leave the destination untouched.
#include "../src/meshoptimizer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <sys/resource.h>

#include <vector>

static size_t gHeapCurrent = 0, gHeapPeak = 0, gHeapCalls = 0;

static void* countingAllocate(size_t size)
{
	size_t* p = static_cast<size_t*>(malloc(size + 16));
	p[0] = size;
	gHeapCurrent += size;
	gHeapCalls++;
	if (gHeapCurrent > gHeapPeak)
		gHeapPeak = gHeapCurrent;
	return reinterpret_cast<char*>(p) + 16;
}

static void countingDeallocate(void* ptr)
{
	size_t* p = reinterpret_cast<size_t*>(static_cast<char*>(ptr) - 16);
	gHeapCurrent -= p[0];
	free(p);
}

static double now()
{
	timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static size_t maxRss()
{
	rusage ru;
	getrusage(RUSAGE_SELF, &ru);
#ifdef __APPLE__
	return size_t(ru.ru_maxrss);
#else
	return size_t(ru.ru_maxrss) * 1024;
#endif
}

static unsigned int gRng = 12345;

static unsigned int rnd()
{
	gRng = gRng * 1664525 + 1013904223;
	return gRng >> 8;
}

static void makeVertices(std::vector<unsigned char>& data, size_t count, size_t stride)
{
	data.resize(count * stride);
	for (size_t i = 0; i < count; ++i)
		for (size_t k = 0; k < stride; ++k)
			data[i * stride + k] = (unsigned char)((k < stride / 2) ? (i * (k + 1)) >> (k % 3) : rnd() % (k + 2));
}

static void makeGrid(std::vector<unsigned int>& indices, unsigned int side)
{
	for (unsigned int y = 0; y + 1 < side; ++y)
		for (unsigned int x = 0; x + 1 < side; ++x)
		{
			unsigned int v = y * side + x;
			unsigned int tri[6] = {v, v + 1, v + side, v + 1, v + side + 1, v + side};
			indices.insert(indices.end(), tri, tri + 6);
		}
}

static void sweep(const char* name, const std::vector<unsigned char>& encoded, size_t count, size_t size, int (*decode)(void*, size_t, size_t, const unsigned char*, size_t))
{
	std::vector<unsigned char> dest(count * size);
	int rejected = 0, clobbered = 0;

	for (int pass = 0; pass < 2000; ++pass)
	{
		std::vector<unsigned char> copy(encoded);
		if (pass % 2 == 0)
			copy.resize(rnd() % (copy.size() + 1));
		else
			copy[rnd() % copy.size()] ^= (unsigned char)(1 << (rnd() % 8));

		memset(&dest[0], 0xcd, dest.size());

		unsigned char* input = static_cast<unsigned char*>(malloc(copy.size() ? copy.size() : 1));
		if (!copy.empty())
			memcpy(input, &copy[0], copy.size());

		int rc = decode(&dest[0], count, size, input, copy.size());
		free(input);

		if (rc != 0)
		{
			rejected++;
			for (size_t i = 0; i < dest.size(); ++i)
				if (dest[i] != 0xcd)
				{
					clobbered++;
					break;
				}
		}
	}

	printf("%-16s sweep: %d rejected, %d rejected streams modified destination\n", name, rejected, clobbered);
}

static int decodeVertex(void* d, size_t c, size_t s, const unsigned char* b, size_t n) { return meshopt_decodeVertexBuffer(d, c, s, b, n); }
static int decodeIndex(void* d, size_t c, size_t s, const unsigned char* b, size_t n) { return meshopt_decodeIndexBuffer(d, c, s, b, n); }
static int decodeSequence(void* d, size_t c, size_t s, const unsigned char* b, size_t n) { return meshopt_decodeIndexSequence(d, c, s, b, n); }

static void bench(const char* name, const std::vector<unsigned char>& encoded, size_t count, size_t size, int (*decode)(void*, size_t, size_t, const unsigned char*, size_t))
{
	std::vector<unsigned char> dest(count * size, 1);

	gHeapPeak = gHeapCurrent = gHeapCalls = 0;
	size_t rss0 = maxRss();
	double best = 1e9;

	for (int i = 0; i < 5; ++i)
	{
		double t0 = now();
		int rc = decode(&dest[0], count, size, &encoded[0], encoded.size());
		double t1 = now();
		if (rc != 0)
			printf("%s: unexpected error %d\n", name, rc);
		best = t1 - t0 < best ? t1 - t0 : best;
	}

	printf("%-16s %8.1f MB out, %8.1f MB/s, peak heap %.1f MB in %d calls, max RSS growth %.1f MB\n", name,
	    double(dest.size()) / 1e6, double(dest.size()) / 1e6 / best, double(gHeapPeak) / 1e6, int(gHeapCalls), double(maxRss() - rss0) / 1e6);
}

int main()
{
	meshopt_setAllocator(countingAllocate, countingDeallocate);

	const size_t vertex_count = 1 << 20, stride = 32;
	std::vector<unsigned char> vertices;
	makeVertices(vertices, vertex_count, stride);

	std::vector<unsigned char> vb(meshopt_encodeVertexBufferBound(vertex_count, stride));
	vb.resize(meshopt_encodeVertexBuffer(&vb[0], vb.size(), &vertices[0], vertex_count, stride));

	std::vector<unsigned int> indices;
	makeGrid(indices, 1024);

	std::vector<unsigned char> ib(meshopt_encodeIndexBufferBound(indices.size(), 1024 * 1024));
	ib.resize(meshopt_encodeIndexBuffer(&ib[0], ib.size(), &indices[0], indices.size()));

	std::vector<unsigned char> is(meshopt_encodeIndexSequenceBound(indices.size(), 1024 * 1024));
	is.resize(meshopt_encodeIndexSequence(&is[0], is.size(), &indices[0], indices.size()));

	bench("vertex", vb, vertex_count, stride, decodeVertex);
	bench("index", ib, indices.size(), 4, decodeIndex);
	bench("sequence", is, indices.size(), 4, decodeSequence);

	std::vector<unsigned char> small(vb.begin(), vb.end());
	small.resize(meshopt_encodeVertexBuffer(&small[0], small.size(), &vertices[0], 300, stride));
	sweep("vertex", small, 300, stride, decodeVertex);

	std::vector<unsigned char> smallib(meshopt_encodeIndexBufferBound(600, 1024 * 1024));
	smallib.resize(meshopt_encodeIndexBuffer(&smallib[0], smallib.size(), &indices[0], 600));
	sweep("index", smallib, 600, 4, decodeIndex);

	std::vector<unsigned char> smallis(meshopt_encodeIndexSequenceBound(600, 1024 * 1024));
	smallis.resize(meshopt_encodeIndexSequence(&smallis[0], smallis.size(), &indices[0], 600));
	sweep("sequence", smallis, 600, 4, decodeSequence);

	return 0;
}
