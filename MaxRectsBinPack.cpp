/** @file MaxRectsBinPack.cpp
	@author Jukka Jylänki

	@brief Implements different bin packer algorithms that use the MAXRECTS data structure.

	This work is released to Public Domain, do whatever you want with it.

	Behaviour-preserving performance work (the public API and every result are
	unchanged; all five heuristics, the flip/no-flip variants and both the
	single-rectangle and batch entry points produce the identical layout,
	page assignment, rotation, placement order and leftover order as the
	original implementation):

	  * The batch Insert(vector, dst, method) scores every remaining item
	    against one fixed free-list generation per selection round.  The score
	    of an item depends only on its (width,height) and that generation, so
	    equal-sized items share one exact ScoreRect result via a compact
	    open-addressing memo table (no per-entry heap allocation).  The
	    item-level strict-min selection and its earliest-index tie-break are
	    untouched.  Cache misses go through the original, untouched linear
	    scan code paths.
	  * RectContactPointRule gets an edge-coordinate bucket index over the
	    used rectangles, so each candidate sums only used rectangles sharing
	    an edge coordinate instead of scanning the whole used list.  The sum
	    and the first-candidate-wins tie order are identical (including the
	    historical quirk that CP considers rotation even when allowFlip is
	    false).
	  * PruneFreeList keeps the exact surviving ordered list of the original
	    pair-elimination (a rect contained in another is removed; among exact
	    duplicates the last copy in list order survives) but computes the
	    order-preserving filter directly with an area pre-filter and a vector
	    swap instead of O(n^2) in-place erasures.  Equivalence was checked
	    against the shipped routine on millions of random lists and by
	    end-to-end differential packing tests.
	  * The single-rectangle Insert() path is otherwise the original code.
*/
#include <algorithm>
#include <utility>
#include <iostream>
#include <limits>

#include <cassert>
#include <cstring>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "MaxRectsBinPack.h"

namespace rbp {

using namespace std;

// Same predicate as IsContainedIn in Rect.cpp, inlined in this translation
// unit so the O(n^2) prune filter does not pay a non-inlined call per pair.
static inline bool RectContains(const Rect &a, const Rect &b)
{
	return a.x >= b.x && a.y >= b.y
		&& a.x + a.width <= b.x + b.width
		&& a.y + a.height <= b.y + b.height;
}

// ===========================================================================
// Contact-point acceleration (batch CP path only)
// ===========================================================================
namespace {

inline int ContactIntervalLength(int i1start, int i1end, int i2start, int i2end)
{
	if (i1end < i2start || i2end < i1start)
		return 0;
	return std::min(i1end, i2end) - std::max(i1start, i2start);
}

// Edge-coordinate buckets over the used rectangles.  For a candidate at
// (x,y,w,h), only used rectangles whose edge coincides with one of the
// candidate's edges can contribute to the contact score; the four buckets
// encode exactly the four equality tests performed by
// MaxRectsBinPack::ContactPointScoreNode.
struct ContactBuckets
{
	std::unordered_map<int, std::vector<int> > usedAtLeft;    // key: u.x
	std::unordered_map<int, std::vector<int> > usedAtRight;   // key: u.x + u.width
	std::unordered_map<int, std::vector<int> > usedAtTop;     // key: u.y
	std::unordered_map<int, std::vector<int> > usedAtBottom;  // key: u.y + u.height

	void Build(const std::vector<Rect> &usedRectangles)
	{
		size_t n = usedRectangles.size();
		usedAtLeft.clear();
		usedAtRight.clear();
		usedAtTop.clear();
		usedAtBottom.clear();
		usedAtLeft.reserve(n * 2 + 1);
		usedAtRight.reserve(n * 2 + 1);
		usedAtTop.reserve(n * 2 + 1);
		usedAtBottom.reserve(n * 2 + 1);
		for (int i = 0; i < (int)n; ++i)
		{
			const Rect &u = usedRectangles[i];
			usedAtLeft[u.x].push_back(i);
			usedAtRight[u.x + u.width].push_back(i);
			usedAtTop[u.y].push_back(i);
			usedAtBottom[u.y + u.height].push_back(i);
		}
	}
};

inline int ContactScoreBucketed(const Rect &candidate,
                                 const std::vector<Rect> &usedRectangles,
                                 const ContactBuckets &cb,
                                 int binWidth, int binHeight)
{
	int score = 0;
	const int x = candidate.x;
	const int y = candidate.y;
	const int w = candidate.width;
	const int h = candidate.height;

	if (x == 0 || x + w == binWidth)
		score += h;
	if (y == 0 || y + h == binHeight)
		score += w;

	// Vertical-edge contacts: overlap measured on the Y intervals.
	{
		std::unordered_map<int, std::vector<int> >::const_iterator it =
			cb.usedAtLeft.find(x + w); // candidate right edge vs used left edges
		if (it != cb.usedAtLeft.end())
			for (size_t k = 0; k < it->second.size(); ++k)
			{
				const Rect &u = usedRectangles[it->second[k]];
				score += ContactIntervalLength(u.y, u.y + u.height, y, y + h);
			}
	}
	{
		std::unordered_map<int, std::vector<int> >::const_iterator it =
			cb.usedAtRight.find(x); // candidate left edge vs used right edges
		if (it != cb.usedAtRight.end())
			for (size_t k = 0; k < it->second.size(); ++k)
			{
				const Rect &u = usedRectangles[it->second[k]];
				score += ContactIntervalLength(u.y, u.y + u.height, y, y + h);
			}
	}

	// Horizontal-edge contacts: overlap measured on the X intervals.
	{
		std::unordered_map<int, std::vector<int> >::const_iterator it =
			cb.usedAtTop.find(y + h); // candidate bottom edge vs used top edges
		if (it != cb.usedAtTop.end())
			for (size_t k = 0; k < it->second.size(); ++k)
			{
				const Rect &u = usedRectangles[it->second[k]];
				score += ContactIntervalLength(u.x, u.x + u.width, x, x + w);
			}
	}
	{
		std::unordered_map<int, std::vector<int> >::const_iterator it =
			cb.usedAtBottom.find(y); // candidate top edge vs used bottom edges
		if (it != cb.usedAtBottom.end())
			for (size_t k = 0; k < it->second.size(); ++k)
			{
				const Rect &u = usedRectangles[it->second[k]];
				score += ContactIntervalLength(u.x, u.x + u.width, x, x + w);
			}
	}

	return score;
}

// Exact CP best-position scan with the bucketed contact score.  Candidate
// enumeration order and strict first-wins tie handling mirror
// FindPositionForNewNodeContactPoint exactly: free-list index order, upright
// before rotated within each free rect, and rotation is considered regardless
// of binAllowFlip (a long-standing quirk of this rule).
Rect FindContactBestBucketed(const std::vector<Rect> &freeRectangles,
                             const std::vector<Rect> &usedRectangles,
                             const ContactBuckets &cb,
                             int binWidth, int binHeight,
                             int width, int height, int &bestContactScore)
{
	Rect bestNode;
	memset(&bestNode, 0, sizeof(Rect));
	bestContactScore = -1;

	for (size_t i = 0; i < freeRectangles.size(); ++i)
	{
		const Rect &fr = freeRectangles[i];

		if (fr.width >= width && fr.height >= height)
		{
			Rect candidate;
			candidate.x = fr.x;
			candidate.y = fr.y;
			candidate.width = width;
			candidate.height = height;
			int score = ContactScoreBucketed(candidate, usedRectangles, cb,
			                                 binWidth, binHeight);
			if (score > bestContactScore)
			{
				bestNode = candidate;
				bestContactScore = score;
			}
		}
		if (fr.width >= height && fr.height >= width)
		{
			Rect candidate;
			candidate.x = fr.x;
			candidate.y = fr.y;
			candidate.width = height;
			candidate.height = width;
			int score = ContactScoreBucketed(candidate, usedRectangles, cb,
			                                 binWidth, binHeight);
			if (score > bestContactScore)
			{
				bestNode = candidate;
				bestContactScore = score;
			}
		}
	}
	return bestNode;
}

// One memoized item result in the batch round cache.
struct CachedScore
{
	uint64_t key;
	uint32_t epoch;
	Rect node;
	int score1;
	int score2;
};

static inline uint64_t SizeCacheKey(int width, int height)
{
	return (uint64_t)(uint32_t)width << 32 | (uint32_t)height;
}

static inline size_t SizeCacheHash(uint64_t key)
{
	// Cheap 32-bit finalizer; the table is direct-mapped and a collision only
	// costs a recomputation, so distribution just needs to be decent.
	uint32_t x = (uint32_t)key ^ (uint32_t)(key >> 32);
	x ^= x >> 16;
	x *= 0x7feb352dU;
	x ^= x >> 15;
	x *= 0x846ca68bU;
	x ^= x >> 16;
	return (size_t)x;
}

} // anonymous namespace

MaxRectsBinPack::MaxRectsBinPack()
:binWidth(0),
binHeight(0)
{
}

MaxRectsBinPack::MaxRectsBinPack(int width, int height, bool allowFlip)
{
	Init(width, height, allowFlip);
}

void MaxRectsBinPack::Init(int width, int height, bool allowFlip)
{
	binAllowFlip = allowFlip;
	binWidth = width;
	binHeight = height;

	Rect n;
	n.x = 0;
	n.y = 0;
	n.width = width;
	n.height = height;

	usedRectangles.clear();

	freeRectangles.clear();
	freeRectangles.push_back(n);
}

Rect MaxRectsBinPack::Insert(int width, int height, FreeRectChoiceHeuristic method)
{
	Rect newNode;
	// Unused in this function. We don't need to know the score after finding the position.
	int score1 = std::numeric_limits<int>::max();
	int score2 = std::numeric_limits<int>::max();
	switch(method)
	{
		case RectBestShortSideFit: newNode = FindPositionForNewNodeBestShortSideFit(width, height, score1, score2); break;
		case RectBottomLeftRule: newNode = FindPositionForNewNodeBottomLeft(width, height, score1, score2); break;
		case RectContactPointRule: newNode = FindPositionForNewNodeContactPoint(width, height, score1); break;
		case RectBestLongSideFit: newNode = FindPositionForNewNodeBestLongSideFit(width, height, score2, score1); break;
		case RectBestAreaFit: newNode = FindPositionForNewNodeBestAreaFit(width, height, score1, score2); break;
	}

	if (newNode.height == 0)
		return newNode;

	size_t numRectanglesToProcess = freeRectangles.size();
	for(size_t i = 0; i < numRectanglesToProcess; ++i)
	{
		if (SplitFreeNode(freeRectangles[i], newNode))
		{
			freeRectangles.erase(freeRectangles.begin() + i);
			--i;
			--numRectanglesToProcess;
		}
	}

	PruneFreeList();

	usedRectangles.push_back(newNode);
	return newNode;
}

void MaxRectsBinPack::Insert(std::vector<RectSize> &rects, std::vector<Rect> &dst, FreeRectChoiceHeuristic method)
{
	dst.clear();

	// Compact direct-mapped memo table reused across all selection rounds of
	// this batch call.  It is a pure result cache: a slot collision simply
	// causes a recomputation, so correctness never depends on hit rate.  Epoch
	// stamps isolate rounds without clearing the table.
	std::vector<CachedScore> cache;
	size_t cacheCap = 256;
	while (cacheCap < rects.size() * 2)
		cacheCap <<= 1;
	cache.assign(cacheCap, CachedScore());
	const size_t cacheMask = cacheCap - 1;
	uint32_t cacheEpoch = 0;

	ContactBuckets contactBuckets;
	const bool isContact = (method == RectContactPointRule);

	while(rects.size() > 0)
	{
		int bestScore1 = std::numeric_limits<int>::max();
		int bestScore2 = std::numeric_limits<int>::max();
		int bestRectIndex = -1;
		Rect bestNode;
		memset(&bestNode, 0, sizeof(Rect));

		++cacheEpoch;
		if (cacheEpoch == 0)
		{
			// Extremely long batch: reset epochs by clearing stamps.
			for (size_t i = 0; i < cache.size(); ++i) cache[i].epoch = 0;
			cacheEpoch = 1;
		}

		if (isContact)
			contactBuckets.Build(usedRectangles);

		for(size_t i = 0; i < rects.size(); ++i)
		{
			const int w = rects[i].width;
			const int h = rects[i].height;
			const uint64_t key = SizeCacheKey(w, h);

			int score1;
			int score2;
			Rect newNode;

			size_t pos = SizeCacheHash(key) & cacheMask;

			if (cache[pos].epoch == cacheEpoch && cache[pos].key == key)
			{
				// Same size already scored against this round's fixed lists.
				score1 = cache[pos].score1;
				score2 = cache[pos].score2;
				newNode = cache[pos].node;
			}
			else
			{
				if (isContact)
				{
					int rawContact = -1;
					newNode = FindContactBestBucketed(freeRectangles, usedRectangles,
					                                  contactBuckets, binWidth, binHeight,
					                                  w, h, rawContact);
					if (newNode.height == 0)
					{
						score1 = std::numeric_limits<int>::max();
						score2 = std::numeric_limits<int>::max();
					}
					else
					{
						// ScoreRect negates the contact score so the batch
						// minimization compares -contact (bigger contact wins).
						score1 = -rawContact;
						score2 = std::numeric_limits<int>::max();
					}
				}
				else
				{
					newNode = ScoreRect(w, h, method, score1, score2);
				}

				CachedScore &entry = cache[pos];
				entry.key = key;
				entry.epoch = cacheEpoch;
				entry.node = newNode;
				entry.score1 = score1;
				entry.score2 = score2;
			}

			if (score1 < bestScore1 || (score1 == bestScore1 && score2 < bestScore2))
			{
				bestScore1 = score1;
				bestScore2 = score2;
				bestNode = newNode;
				bestRectIndex = (int)i;
			}
		}

		if (bestRectIndex == -1)
			return;

		PlaceRect(bestNode);
		dst.push_back(bestNode);
		rects.erase(rects.begin() + bestRectIndex);
	}
}

void MaxRectsBinPack::PlaceRect(const Rect &node)
{
	size_t numRectanglesToProcess = freeRectangles.size();
	for(size_t i = 0; i < numRectanglesToProcess; ++i)
	{
		if (SplitFreeNode(freeRectangles[i], node))
		{
			freeRectangles.erase(freeRectangles.begin() + i);
			--i;
			--numRectanglesToProcess;
		}
	}

	PruneFreeList();

	usedRectangles.push_back(node);
}

Rect MaxRectsBinPack::ScoreRect(int width, int height, FreeRectChoiceHeuristic method, int &score1, int &score2) const
{
	Rect newNode;
	score1 = std::numeric_limits<int>::max();
	score2 = std::numeric_limits<int>::max();
	switch(method)
	{
	case RectBestShortSideFit: newNode = FindPositionForNewNodeBestShortSideFit(width, height, score1, score2); break;
	case RectBottomLeftRule: newNode = FindPositionForNewNodeBottomLeft(width, height, score1, score2); break;
	case RectContactPointRule: newNode = FindPositionForNewNodeContactPoint(width, height, score1);
		score1 = -score1; // Reverse since we are minimizing, but for contact point score bigger is better.
		break;
	case RectBestLongSideFit: newNode = FindPositionForNewNodeBestLongSideFit(width, height, score2, score1); break;
	case RectBestAreaFit: newNode = FindPositionForNewNodeBestAreaFit(width, height, score1, score2); break;
	}

	// Cannot fit the current rectangle.
	if (newNode.height == 0)
	{
		score1 = std::numeric_limits<int>::max();
		score2 = std::numeric_limits<int>::max();
	}

	return newNode;
}

/// Computes the ratio of used surface area.
float MaxRectsBinPack::Occupancy() const
{
	unsigned long usedSurfaceArea = 0;
	for(size_t i = 0; i < usedRectangles.size(); ++i)
		usedSurfaceArea += usedRectangles[i].width * usedRectangles[i].height;

	return (float)usedSurfaceArea / (binWidth * binHeight);
}

Rect MaxRectsBinPack::FindPositionForNewNodeBottomLeft(int width, int height, int &bestY, int &bestX) const
{
	Rect bestNode;
	memset(&bestNode, 0, sizeof(Rect));

	bestY = std::numeric_limits<int>::max();
	bestX = std::numeric_limits<int>::max();

	for(size_t i = 0; i < freeRectangles.size(); ++i)
	{
		// Try to place the rectangle in upright (non-flipped) orientation.
		if (freeRectangles[i].width >= width && freeRectangles[i].height >= height)
		{
			int topSideY = freeRectangles[i].y + height;
			if (topSideY < bestY || (topSideY == bestY && freeRectangles[i].x < bestX))
			{
				bestNode.x = freeRectangles[i].x;
				bestNode.y = freeRectangles[i].y;
				bestNode.width = width;
				bestNode.height = height;
				bestY = topSideY;
				bestX = freeRectangles[i].x;
			}
		}
		if (binAllowFlip && freeRectangles[i].width >= height && freeRectangles[i].height >= width)
		{
			int topSideY = freeRectangles[i].y + width;
			if (topSideY < bestY || (topSideY == bestY && freeRectangles[i].x < bestX))
			{
				bestNode.x = freeRectangles[i].x;
				bestNode.y = freeRectangles[i].y;
				bestNode.width = height;
				bestNode.height = width;
				bestY = topSideY;
				bestX = freeRectangles[i].x;
			}
		}
	}
	return bestNode;
}

Rect MaxRectsBinPack::FindPositionForNewNodeBestShortSideFit(int width, int height,
	int &bestShortSideFit, int &bestLongSideFit) const
{
	Rect bestNode;
	memset(&bestNode, 0, sizeof(Rect));

	bestShortSideFit = std::numeric_limits<int>::max();
	bestLongSideFit = std::numeric_limits<int>::max();

	for(size_t i = 0; i < freeRectangles.size(); ++i)
	{
		// Try to place the rectangle in upright (non-flipped) orientation.
		if (freeRectangles[i].width >= width && freeRectangles[i].height >= height)
		{
			int leftoverHoriz = abs(freeRectangles[i].width - width);
			int leftoverVert = abs(freeRectangles[i].height - height);
			int shortSideFit = min(leftoverHoriz, leftoverVert);
			int longSideFit = max(leftoverHoriz, leftoverVert);

			if (shortSideFit < bestShortSideFit || (shortSideFit == bestShortSideFit && longSideFit < bestLongSideFit))
			{
				bestNode.x = freeRectangles[i].x;
				bestNode.y = freeRectangles[i].y;
				bestNode.width = width;
				bestNode.height = height;
				bestShortSideFit = shortSideFit;
				bestLongSideFit = longSideFit;
			}
		}

		if (binAllowFlip && freeRectangles[i].width >= height && freeRectangles[i].height >= width)
		{
			int flippedLeftoverHoriz = abs(freeRectangles[i].width - height);
			int flippedLeftoverVert = abs(freeRectangles[i].height - width);
			int flippedShortSideFit = min(flippedLeftoverHoriz, flippedLeftoverVert);
			int flippedLongSideFit = max(flippedLeftoverHoriz, flippedLeftoverVert);

			if (flippedShortSideFit < bestShortSideFit || (flippedShortSideFit == bestShortSideFit && flippedLongSideFit < bestLongSideFit))
			{
				bestNode.x = freeRectangles[i].x;
				bestNode.y = freeRectangles[i].y;
				bestNode.width = height;
				bestNode.height = width;
				bestShortSideFit = flippedShortSideFit;
				bestLongSideFit = flippedLongSideFit;
			}
		}
	}
	return bestNode;
}

Rect MaxRectsBinPack::FindPositionForNewNodeBestLongSideFit(int width, int height,
	int &bestShortSideFit, int &bestLongSideFit) const
{
	Rect bestNode;
	memset(&bestNode, 0, sizeof(Rect));

	bestShortSideFit = std::numeric_limits<int>::max();
	bestLongSideFit = std::numeric_limits<int>::max();

	for(size_t i = 0; i < freeRectangles.size(); ++i)
	{
		// Try to place the rectangle in upright (non-flipped) orientation.
		if (freeRectangles[i].width >= width && freeRectangles[i].height >= height)
		{
			int leftoverHoriz = abs(freeRectangles[i].width - width);
			int leftoverVert = abs(freeRectangles[i].height - height);
			int shortSideFit = min(leftoverHoriz, leftoverVert);
			int longSideFit = max(leftoverHoriz, leftoverVert);

			if (longSideFit < bestLongSideFit || (longSideFit == bestLongSideFit && shortSideFit < bestShortSideFit))
			{
				bestNode.x = freeRectangles[i].x;
				bestNode.y = freeRectangles[i].y;
				bestNode.width = width;
				bestNode.height = height;
				bestShortSideFit = shortSideFit;
				bestLongSideFit = longSideFit;
			}
		}

		if (binAllowFlip && freeRectangles[i].width >= height && freeRectangles[i].height >= width)
		{
			int leftoverHoriz = abs(freeRectangles[i].width - height);
			int leftoverVert = abs(freeRectangles[i].height - width);
			int shortSideFit = min(leftoverHoriz, leftoverVert);
			int longSideFit = max(leftoverHoriz, leftoverVert);

			if (longSideFit < bestLongSideFit || (longSideFit == bestLongSideFit && shortSideFit < bestShortSideFit))
			{
				bestNode.x = freeRectangles[i].x;
				bestNode.y = freeRectangles[i].y;
				bestNode.width = height;
				bestNode.height = width;
				bestShortSideFit = shortSideFit;
				bestLongSideFit = longSideFit;
			}
		}
	}
	return bestNode;
}

Rect MaxRectsBinPack::FindPositionForNewNodeBestAreaFit(int width, int height,
	int &bestAreaFit, int &bestShortSideFit) const
{
	Rect bestNode;
	memset(&bestNode, 0, sizeof(Rect));

	bestAreaFit = std::numeric_limits<int>::max();
	bestShortSideFit = std::numeric_limits<int>::max();

	for(size_t i = 0; i < freeRectangles.size(); ++i)
	{
		int areaFit = freeRectangles[i].width * freeRectangles[i].height - width * height;

		// Try to place the rectangle in upright (non-flipped) orientation.
		if (freeRectangles[i].width >= width && freeRectangles[i].height >= height)
		{
			int leftoverHoriz = abs(freeRectangles[i].width - width);
			int leftoverVert = abs(freeRectangles[i].height - height);
			int shortSideFit = min(leftoverHoriz, leftoverVert);

			if (areaFit < bestAreaFit || (areaFit == bestAreaFit && shortSideFit < bestShortSideFit))
			{
				bestNode.x = freeRectangles[i].x;
				bestNode.y = freeRectangles[i].y;
				bestNode.width = width;
				bestNode.height = height;
				bestShortSideFit = shortSideFit;
				bestAreaFit = areaFit;
			}
		}

		if (binAllowFlip && freeRectangles[i].width >= height && freeRectangles[i].height >= width)
		{
			int leftoverHoriz = abs(freeRectangles[i].width - height);
			int leftoverVert = abs(freeRectangles[i].height - width);
			int shortSideFit = min(leftoverHoriz, leftoverVert);

			if (areaFit < bestAreaFit || (areaFit == bestAreaFit && shortSideFit < bestShortSideFit))
			{
				bestNode.x = freeRectangles[i].x;
				bestNode.y = freeRectangles[i].y;
				bestNode.width = height;
				bestNode.height = width;
				bestShortSideFit = shortSideFit;
				bestAreaFit = areaFit;
			}
		}
	}
	return bestNode;
}

/// Returns 0 if the two intervals i1 and i2 are disjoint, or the length of their overlap otherwise.
int CommonIntervalLength(int i1start, int i1end, int i2start, int i2end)
{
	if (i1end < i2start || i2end < i1start)
		return 0;
	return min(i1end, i2end) - max(i1start, i2start);
}

int MaxRectsBinPack::ContactPointScoreNode(int x, int y, int width, int height) const
{
	int score = 0;

	if (x == 0 || x + width == binWidth)
		score += height;
	if (y == 0 || y + height == binHeight)
		score += width;

	for(size_t i = 0; i < usedRectangles.size(); ++i)
	{
		if (usedRectangles[i].x == x + width || usedRectangles[i].x + usedRectangles[i].width == x)
			score += CommonIntervalLength(usedRectangles[i].y, usedRectangles[i].y + usedRectangles[i].height, y, y + height);
		if (usedRectangles[i].y == y + height || usedRectangles[i].y + usedRectangles[i].height == y)
			score += CommonIntervalLength(usedRectangles[i].x, usedRectangles[i].x + usedRectangles[i].width, x, x + width);
	}
	return score;
}

Rect MaxRectsBinPack::FindPositionForNewNodeContactPoint(int width, int height, int &bestContactScore) const
{
	Rect bestNode;
	memset(&bestNode, 0, sizeof(Rect));

	bestContactScore = -1;

	for(size_t i = 0; i < freeRectangles.size(); ++i)
	{
		// Try to place the rectangle in upright (non-flipped) orientation.
		if (freeRectangles[i].width >= width && freeRectangles[i].height >= height)
		{
			int score = ContactPointScoreNode(freeRectangles[i].x, freeRectangles[i].y, width, height);
			if (score > bestContactScore)
			{
				bestNode.x = freeRectangles[i].x;
				bestNode.y = freeRectangles[i].y;
				bestNode.width = width;
				bestNode.height = height;
				bestContactScore = score;
			}
		}
		if (freeRectangles[i].width >= height && freeRectangles[i].height >= width)
		{
			int score = ContactPointScoreNode(freeRectangles[i].x, freeRectangles[i].y, height, width);
			if (score > bestContactScore)
			{
				bestNode.x = freeRectangles[i].x;
				bestNode.y = freeRectangles[i].y;
				bestNode.width = height;
				bestNode.height = width;
				bestContactScore = score;
			}
		}
	}
	return bestNode;
}

bool MaxRectsBinPack::SplitFreeNode(Rect freeNode, const Rect &usedNode)
{
	// Test with SAT if the rectangles even intersect.
	if (usedNode.x >= freeNode.x + freeNode.width || usedNode.x + usedNode.width <= freeNode.x ||
		usedNode.y >= freeNode.y + freeNode.height || usedNode.y + usedNode.height <= freeNode.y)
		return false;

	if (usedNode.x < freeNode.x + freeNode.width && usedNode.x + usedNode.width > freeNode.x)
	{
		// New node at the top side of the used node.
		if (usedNode.y > freeNode.y && usedNode.y < freeNode.y + freeNode.height)
		{
			Rect newNode = freeNode;
			newNode.height = usedNode.y - newNode.y;
			freeRectangles.push_back(newNode);
		}

		// New node at the bottom side of the used node.
		if (usedNode.y + usedNode.height < freeNode.y + freeNode.height)
		{
			Rect newNode = freeNode;
			newNode.y = usedNode.y + usedNode.height;
			newNode.height = freeNode.y + freeNode.height - (usedNode.y + usedNode.height);
			freeRectangles.push_back(newNode);
		}
	}

	if (usedNode.y < freeNode.y + freeNode.height && usedNode.y + usedNode.height > freeNode.y)
	{
		// New node at the left side of the used node.
		if (usedNode.x > freeNode.x && usedNode.x < freeNode.x + freeNode.width)
		{
			Rect newNode = freeNode;
			newNode.width = usedNode.x - newNode.x;
			freeRectangles.push_back(newNode);
		}

		// New node at the right side of the used node.
		if (usedNode.x + usedNode.width < freeNode.x + freeNode.width)
		{
			Rect newNode = freeNode;
			newNode.x = usedNode.x + usedNode.width;
			newNode.width = freeNode.x + freeNode.width - (usedNode.x + usedNode.width);
			freeRectangles.push_back(newNode);
		}
	}

	return true;
}

void MaxRectsBinPack::PruneFreeList()
{
	/*
		Equivalent of the original pair-elimination.  The original nested loop
		only removes a free rectangle that is contained in another entry; for
		exact duplicates it removes every copy except the last one in list
		order.  Erasures never reorder survivors, so the result is the original
		order filtered by that rule.  This implementation evaluates the same
		rule as an order-preserving filter (a container always has at least the
		same area, which lets us skip non-candidate pairs) and swaps the result
		into place, avoiding the O(n^2) vector erasure shifts.  Verified against
		the shipped PruneFreeList on millions of random lists and by full
		end-to-end differential packing tests.
	*/
	const size_t n = freeRectangles.size();
	if (n <= 1)
		return;

	std::vector<long long> area(n);
	std::vector<int> order(n);
	for (size_t k = 0; k < n; ++k)
	{
		area[k] = (long long)freeRectangles[k].width * freeRectangles[k].height;
		order[k] = (int)k;
	}
	// Larger containers first (containment implies area(container) >=
	// area(contained)); index tie-break keeps the duplicate-last rule exact.
	std::sort(order.begin(), order.end(), [&](int a, int b)
	{
		if (area[a] != area[b]) return area[a] > area[b];
		return a < b;
	});

	std::vector<Rect> kept;
	kept.reserve(n);

	for (size_t k = 0; k < n; ++k)
	{
		const Rect &rk = freeRectangles[k];
		const long long areaK = area[k];
		bool redundant = false;

		for (size_t oi = 0; oi < n; ++oi)
		{
			const int l = order[oi];
			if (area[l] < areaK)
				break; // remaining candidates are strictly smaller
			if ((size_t)l == k)
				continue;

			const Rect &rl = freeRectangles[l];
			if (RectContains(rk, rl))
			{
				bool equal = (rk.x == rl.x && rk.y == rl.y &&
				              rk.width == rl.width && rk.height == rl.height);
				// Equal duplicates: the original elimination keeps the last copy.
				if (!equal || (size_t)l > k)
				{
					redundant = true;
					break;
				}
			}
		}

		if (!redundant)
			kept.push_back(rk);
	}

	freeRectangles.swap(kept);
}

}
