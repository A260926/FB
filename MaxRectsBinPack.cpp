/** @file MaxRectsBinPack.cpp
	@author Jukka Jylänki

	@brief Implements different bin packer algorithms that use the MAXRECTS data structure.

	This work is released to Public Domain, do whatever you want with it.

	Performance note: the packing algorithm, including every tie-breaking decision,
	is identical to the canonical MAXRECTS implementation. The changes here only
	remove redundant computation:
	  - During one scoring round the free-rectangle state is fixed, so ScoreRect
	    results for identical rectangle sizes are computed once and reused.
	  - For the non-contact-point rules, per-size results carry across rounds: only
	    free rectangles freshly created by the last split need to be evaluated. Each
	    free rectangle has a unique, never-reused id, so a cached result is known to
	    stay optimal exactly while its winning id is still alive.
	  - Contact-point scoring only walks used rectangles whose edge coordinates can
	    actually line up (four edge-coordinate buckets) instead of scanning all of them.
	  - Free-list split/prune removals use tombstones plus one ordered compaction
	    instead of O(n) vector erasures.
*/
#include <algorithm>
#include <utility>
#include <iostream>
#include <limits>

#include <cassert>
#include <cstring>
#include <cmath>

#include "MaxRectsBinPack.h"

namespace rbp {

using namespace std;

namespace {
inline long long SizeKey(int width, int height)
{
	return ((long long)width << 32) ^ (unsigned int)height;
}
}

MaxRectsBinPack::MaxRectsBinPack()
:binWidth(0),
binHeight(0),
freeListGeneration(0),
nextFreeId(0),
lastWinnerSlot(-1),
edgeBucketsDirty(false)
{
}

MaxRectsBinPack::MaxRectsBinPack(int width, int height, bool allowFlip)
:freeListGeneration(0),
nextFreeId(0),
lastWinnerSlot(-1),
edgeBucketsDirty(false)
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
	freeRectId.clear();
	freeRectId.push_back(0);
	freeAlive.clear();
	freeAlive.push_back(1);
	idAlive.clear();
	idAlive.push_back(1);
	slotById.clear();
	slotById.push_back(0);
	birthOrder.clear();
	birthOrder.push_back(0);
	generationBirthOffset.clear();
	generationBirthOffset.push_back(1); // ids born into generation 0: just id 0
	nextFreeId = 1;
	lastWinnerSlot = -1;

	freeListGeneration = 0;

	edgeLeft.assign((size_t)binWidth + 1, std::vector<int>());
	edgeRight.assign((size_t)binWidth + 1, std::vector<int>());
	edgeBottom.assign((size_t)binHeight + 1, std::vector<int>());
	edgeTop.assign((size_t)binHeight + 1, std::vector<int>());
	edgeBucketsDirty = false;
}

void MaxRectsBinPack::RebuildEdgeBuckets()
{
	for (size_t x = 0; x < edgeLeft.size(); ++x) edgeLeft[x].clear();
	for (size_t x = 0; x < edgeRight.size(); ++x) edgeRight[x].clear();
	for (size_t y = 0; y < edgeBottom.size(); ++y) edgeBottom[y].clear();
	for (size_t y = 0; y < edgeTop.size(); ++y) edgeTop[y].clear();

	for (size_t i = 0; i < usedRectangles.size(); ++i)
	{
		const Rect &r = usedRectangles[i];
		edgeLeft[r.x].push_back((int)i);
		edgeRight[r.x + r.width].push_back((int)i);
		edgeBottom[r.y].push_back((int)i);
		edgeTop[r.y + r.height].push_back((int)i);
	}
	edgeBucketsDirty = false;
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

	PlaceRectInternal(newNode);

	usedRectangles.push_back(newNode);
	return newNode;
}

void MaxRectsBinPack::Insert(std::vector<RectSize> &rects, std::vector<Rect> &dst, FreeRectChoiceHeuristic method)
{
	dst.clear();

	const bool usePersistent = (method != RectContactPointRule);

	// Parallel tombstone list for the input: placed rectangles are flagged instead
	// of being erased one at a time (an O(n) shift each round).
	std::vector<char> rectAlive(rects.size(), 1);
	size_t aliveCount = rects.size();
	size_t deadSinceCompaction = 0;

	// Per-sprite scoring state. When sizes repeat heavily the size-keyed open
	// addressing table below shares one entry among equal sizes (the intra-round
	// memo is the big win there). When sizes are almost all distinct, sharing almost
	// never happens but hashing is paid on every lookup, so a direct per-index entry
	// array is used instead with zero hashing.
	struct CacheEntry
	{
		long long key;
		unsigned int roundStamp;          // round in which the score was last computed
		unsigned int winnerId;            // unique id of the winning free rectangle
		unsigned int evaluatedGeneration; // newest free-list generation already scanned
		bool didNotFit;                   // this size already failed somewhere in this bin
		int score1, score2;
		Rect node;
		bool persistValid;
		bool slotUsed;
	};

	// Estimate distinctness with a bounded sample to choose the representation in O(n).
	size_t distinctSample = 0;
	{
		size_t cap = 8;
		while (cap < rects.size() * 2 + 1) cap <<= 1;
		std::vector<long long> seen(cap, 0);
		std::vector<char> used(cap, 0);
		const size_t mask = cap - 1;
		for (size_t i = 0; i < rects.size(); ++i)
		{
			long long k = SizeKey(rects[i].width, rects[i].height);
			size_t h = (size_t)((unsigned long long)k * 11400714819323198485ULL) & mask;
			while (used[h] && seen[h] != k) h = (h + 1) & mask;
			if (!used[h]) { used[h] = 1; seen[h] = k; ++distinctSample; }
		}
	}
	const bool shareBySize = (distinctSample * 2 < rects.size()); // majority repeat sizes

	size_t cap = 8;
	while (cap < rects.size() * 2 + 1) cap <<= 1;
	std::vector<CacheEntry> table(shareBySize ? cap : 0);
	const size_t mask = cap - 1;
	std::vector<CacheEntry> perIndex(shareBySize ? 0 : rects.size());
	// Per-index mode: compact, ascending list of still-relevant original indices
	// (neither placed nor known-unfittable). Kept ordered so tie-breaking is unchanged.
	std::vector<int> live;
	if (shareBySize)
		for (size_t k = 0; k < cap; ++k) { table[k].slotUsed = false; table[k].roundStamp = 0; table[k].didNotFit = false; }
	else
	{
		live.resize(rects.size());
		for (size_t k = 0; k < rects.size(); ++k)
		{
			perIndex[k].roundStamp = 0; perIndex[k].didNotFit = false; perIndex[k].persistValid = false;
			live[k] = (int)k;
		}
	}

	auto entryFor = [&](size_t i, long long key) -> CacheEntry&
	{
		if (!shareBySize)
			return perIndex[i];
		size_t h = (size_t)((unsigned long long)key * 11400714819323198485ULL) & mask;
		while (table[h].slotUsed && table[h].key != key)
			h = (h + 1) & mask;
		if (!table[h].slotUsed)
		{
			table[h].slotUsed = true;
			table[h].key = key;
			table[h].persistValid = false;
		}
		return table[h];
	};

	unsigned int currentRound = 0;

	while(aliveCount > 0)
	{
		++currentRound;
		int bestScore1 = std::numeric_limits<int>::max();
		int bestScore2 = std::numeric_limits<int>::max();
		int bestRectIndex = -1;
		Rect bestNode;

		const size_t scanCount = shareBySize ? rects.size() : live.size();
		for(size_t scan = 0; scan < scanCount; ++scan)
		{
			const size_t i = shareBySize ? scan : (size_t)live[scan];
			if (shareBySize && !rectAlive[i])
				continue;

			const long long key = SizeKey(rects[i].width, rects[i].height);
			CacheEntry &e = entryFor(i, key);

			// Already evaluated for this exact free-rectangle state (this round):
			// identical size gives an identical result.
			if (e.roundStamp == currentRound)
			{
				if (e.score1 < bestScore1 ||
					(e.score1 == bestScore1 && e.score2 < bestScore2))
				{
					bestScore1 = e.score1;
					bestScore2 = e.score2;
					bestNode = e.node;
					bestRectIndex = (int)i;
				}
				continue;
			}

			// A size that failed to fit in an earlier state of THIS bin can never fit
			// later: free rectangles only shrink as more sprites are placed. It will be
			// rejected with the rest when the page ends, so skip the redundant full scan.
			if (e.didNotFit)
				continue;

			int score1, score2;
			Rect newNode;

			// Bottom-Left is monotone under splitting: every split child starts at an
			// origin no higher and no lefter than its source (child.y >= source.y,
			// child.x >= source.x), so its topSideY can never be smaller. If the winning
			// free rectangle is still alive, its placement is still the exact optimum and
			// is reused in O(1). The residual rules (BSSF/BLSF) and BestAreaFit are not
			// monotone this way - a tighter child can score better - so they keep the
			// incremental scan over newly born rectangles.
			const bool monotonicCache = usePersistent && (method == RectBottomLeftRule);

			if (usePersistent && e.persistValid &&
				e.winnerId < idAlive.size() && idAlive[e.winnerId] && monotonicCache)
			{
				score1 = e.score1;
				score2 = e.score2;
				newNode = e.node;
			}
			else if (usePersistent && e.persistValid &&
				e.winnerId < idAlive.size() && idAlive[e.winnerId])
			{
				// The winning free rectangle still exists, so the cached best stays
				// valid; only rectangles born later can possibly improve it.
				score1 = e.score1;
				score2 = e.score2;
				newNode = e.node;
				unsigned int winnerId = e.winnerId;
				size_t cursor = (e.evaluatedGeneration < generationBirthOffset.size())
					? generationBirthOffset[e.evaluatedGeneration] : birthOrder.size();
				ScoreRectIncremental(rects[i].width, rects[i].height, method,
					cursor, score1, score2, newNode, winnerId);
				e.score1 = score1;
				e.score2 = score2;
				e.node = newNode;
				e.winnerId = winnerId;
				e.evaluatedGeneration = freeListGeneration;
				e.persistValid = true;
			}
			else if (usePersistent)
			{
				unsigned int winnerId = 0;
				newNode = ScoreRectWithId(rects[i].width, rects[i].height, method,
					score1, score2, winnerId);
				e.winnerId = winnerId;
				e.evaluatedGeneration = freeListGeneration;
				e.score1 = score1;
				e.score2 = score2;
				e.node = newNode;
				e.persistValid = true;
			}
			else
			{
				newNode = ScoreRect(rects[i].width, rects[i].height, method, score1, score2);
				e.score1 = score1;
				e.score2 = score2;
				e.node = newNode;
			}
			e.roundStamp = currentRound;
			if (newNode.height == 0)
				e.didNotFit = true;

			if (score1 < bestScore1 || (score1 == bestScore1 && score2 < bestScore2))
			{
				bestScore1 = score1;
				bestScore2 = score2;
				bestNode = newNode;
				bestRectIndex = (int)i;
			}
		}

		if (bestRectIndex == -1)
			break;

		PlaceRectInternal(bestNode);
		usedRectangles.push_back(bestNode);
		dst.push_back(bestNode);

		rectAlive[bestRectIndex] = 0;
		--aliveCount;
		++deadSinceCompaction;

		if (!shareBySize)
		{
			// Per-index mode: physically drop the placed sprite and any size that can
			// no longer fit, keeping surviving indices ascending. O(alive) per round.
			size_t w = 0;
			for (size_t k = 0; k < live.size(); ++k)
			{
				int idx = live[k];
				if (idx == bestRectIndex || perIndex[idx].didNotFit)
					continue;
				live[w++] = idx;
			}
			live.resize(w);
		}
		else if (deadSinceCompaction * 4 >= rects.size() && deadSinceCompaction > 0)
		{
			// Compact the input list in order once enough tombstones have accumulated.
			// Relative order of survivors never changes, matching the original erases.
			size_t w = 0;
			for (size_t r = 0; r < rects.size(); ++r)
			{
				if (rectAlive[r])
				{
					if (w != r)
						rects[w] = rects[r];
					++w;
				}
			}
			rects.resize(w);
			rectAlive.assign(w, 1);
			aliveCount = w;
			deadSinceCompaction = 0;
		}
	}

	// Write back the surviving (rejected) rectangles in their original order.
	if (deadSinceCompaction > 0)
	{
		size_t w = 0;
		for (size_t r = 0; r < rects.size(); ++r)
		{
			if (rectAlive[r])
			{
				if (w != r)
					rects[w] = rects[r];
				++w;
			}
		}
		rects.resize(w);
	}
}

void MaxRectsBinPack::PlaceRect(const Rect &node)
{
	PlaceRectInternal(node);
	usedRectangles.push_back(node);
}

unsigned int MaxRectsBinPack::MintFreeId()
{
	unsigned int id = nextFreeId++;
	idAlive.push_back(1);
	slotById.push_back((int)freeRectangles.size()); // slot before this append
	birthOrder.push_back(id);
	return id;
}

void MaxRectsBinPack::PlaceRectInternal(const Rect &node)
{
	// Only the free rectangles existing at entry are processed; nodes created by
	// the splits below are appended past this snapshot and handled on the next placement.
	size_t numRectanglesToProcess = freeRectangles.size();
	for(size_t i = 0; i < numRectanglesToProcess; ++i)
	{
		if (!freeAlive[i])
			continue;
		if (SplitFreeNode(freeRectangles[i], node))
		{
			freeAlive[i] = 0;
			idAlive[freeRectId[i]] = 0;
		}
	}

	PruneFreeList(numRectanglesToProcess);
	CompactFreeList();

	++freeListGeneration;
	// Record where the ids of this new generation begin in birthOrder.
	if (generationBirthOffset.size() <= freeListGeneration)
		generationBirthOffset.resize(freeListGeneration + 1, 0);
	generationBirthOffset[freeListGeneration] = birthOrder.size();

	// Incremental edge-bucket maintenance for contact-point scoring.
	if (node.x + node.width <= binWidth && node.y + node.height <= binHeight &&
		node.x >= 0 && node.y >= 0)
	{
		int idx = (int)usedRectangles.size();
		edgeLeft[node.x].push_back(idx);
		edgeRight[node.x + node.width].push_back(idx);
		edgeBottom[node.y].push_back(idx);
		edgeTop[node.y + node.height].push_back(idx);
	}
	else
		edgeBucketsDirty = true;
}

Rect MaxRectsBinPack::ScoreRectWithId(int width, int height, FreeRectChoiceHeuristic method,
	int &score1, int &score2, unsigned int &winnerId)
{
	Rect node = ScoreRect(width, height, method, score1, score2);
	winnerId = (lastWinnerSlot >= 0 && (size_t)lastWinnerSlot < freeRectId.size())
		? freeRectId[lastWinnerSlot] : 0;
	if (node.height == 0)
		winnerId = 0;
	return node;
}

void MaxRectsBinPack::ScoreRectIncremental(int width, int height, FreeRectChoiceHeuristic method,
	size_t birthCursor, int &score1, int &score2, Rect &node, unsigned int &winnerId)
{
	// Re-apply the exact comparisons of the corresponding Find* routine, starting
	// from the cached best, against only the free rectangles born after the entry's
	// previous evaluation. birthOrder lists every id by creation time; slotById maps
	// the surviving ones onto their current slot.
	for (size_t bi = birthCursor; bi < birthOrder.size(); ++bi)
	{
		unsigned int candId = birthOrder[bi];
		if (!idAlive[candId])
			continue;
		size_t i = (size_t)slotById[candId];

		if (method == RectBestShortSideFit)
		{
			int &bestShortSideFit = score1;
			int &bestLongSideFit = score2;
			if (freeRectangles[i].width >= width && freeRectangles[i].height >= height)
			{
				int leftoverHoriz = abs(freeRectangles[i].width - width);
				int leftoverVert = abs(freeRectangles[i].height - height);
				int shortSideFit = min(leftoverHoriz, leftoverVert);
				int longSideFit = max(leftoverHoriz, leftoverVert);
				if (shortSideFit < bestShortSideFit || (shortSideFit == bestShortSideFit && longSideFit < bestLongSideFit))
				{
					node.x = freeRectangles[i].x; node.y = freeRectangles[i].y;
					node.width = width; node.height = height;
					bestShortSideFit = shortSideFit; bestLongSideFit = longSideFit;
					winnerId = freeRectId[i];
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
					node.x = freeRectangles[i].x; node.y = freeRectangles[i].y;
					node.width = height; node.height = width;
					bestShortSideFit = flippedShortSideFit; bestLongSideFit = flippedLongSideFit;
					winnerId = freeRectId[i];
				}
			}
		}
		else if (method == RectBestLongSideFit)
		{
			int &bestShortSideFit = score2;
			int &bestLongSideFit = score1;
			if (freeRectangles[i].width >= width && freeRectangles[i].height >= height)
			{
				int leftoverHoriz = abs(freeRectangles[i].width - width);
				int leftoverVert = abs(freeRectangles[i].height - height);
				int shortSideFit = min(leftoverHoriz, leftoverVert);
				int longSideFit = max(leftoverHoriz, leftoverVert);
				if (longSideFit < bestLongSideFit || (longSideFit == bestLongSideFit && shortSideFit < bestShortSideFit))
				{
					node.x = freeRectangles[i].x; node.y = freeRectangles[i].y;
					node.width = width; node.height = height;
					bestShortSideFit = shortSideFit; bestLongSideFit = longSideFit;
					winnerId = freeRectId[i];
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
					node.x = freeRectangles[i].x; node.y = freeRectangles[i].y;
					node.width = height; node.height = width;
					bestShortSideFit = shortSideFit; bestLongSideFit = longSideFit;
					winnerId = freeRectId[i];
				}
			}
		}
		else if (method == RectBestAreaFit)
		{
			int &bestAreaFit = score1;
			int &bestShortSideFit = score2;
			int areaFit = freeRectangles[i].width * freeRectangles[i].height - width * height;
			if (freeRectangles[i].width >= width && freeRectangles[i].height >= height)
			{
				int leftoverHoriz = abs(freeRectangles[i].width - width);
				int leftoverVert = abs(freeRectangles[i].height - height);
				int shortSideFit = min(leftoverHoriz, leftoverVert);
				if (areaFit < bestAreaFit || (areaFit == bestAreaFit && shortSideFit < bestShortSideFit))
				{
					node.x = freeRectangles[i].x; node.y = freeRectangles[i].y;
					node.width = width; node.height = height;
					bestShortSideFit = shortSideFit; bestAreaFit = areaFit;
					winnerId = freeRectId[i];
				}
			}
			if (binAllowFlip && freeRectangles[i].width >= height && freeRectangles[i].height >= width)
			{
				int leftoverHoriz = abs(freeRectangles[i].width - height);
				int leftoverVert = abs(freeRectangles[i].height - width);
				int shortSideFit = min(leftoverHoriz, leftoverVert);
				if (areaFit < bestAreaFit || (areaFit == bestAreaFit && shortSideFit < bestShortSideFit))
				{
					node.x = freeRectangles[i].x; node.y = freeRectangles[i].y;
					node.width = height; node.height = width;
					bestShortSideFit = shortSideFit; bestAreaFit = areaFit;
					winnerId = freeRectId[i];
				}
			}
		}
		else if (method == RectBottomLeftRule)
		{
			int &bestY = score1;
			int &bestX = score2;
			if (freeRectangles[i].width >= width && freeRectangles[i].height >= height)
			{
				int topSideY = freeRectangles[i].y + height;
				if (topSideY < bestY || (topSideY == bestY && freeRectangles[i].x < bestX))
				{
					node.x = freeRectangles[i].x; node.y = freeRectangles[i].y;
					node.width = width; node.height = height;
					bestY = topSideY; bestX = freeRectangles[i].x;
					winnerId = freeRectId[i];
				}
			}
			if (binAllowFlip && freeRectangles[i].width >= height && freeRectangles[i].height >= width)
			{
				int topSideY = freeRectangles[i].y + width;
				if (topSideY < bestY || (topSideY == bestY && freeRectangles[i].x < bestX))
				{
					node.x = freeRectangles[i].x; node.y = freeRectangles[i].y;
					node.width = height; node.height = width;
					bestY = topSideY; bestX = freeRectangles[i].x;
					winnerId = freeRectId[i];
				}
			}
		}
	}
}

Rect MaxRectsBinPack::ScoreRect(int width, int height, FreeRectChoiceHeuristic method, int &score1, int &score2)
{
	Rect newNode;
	lastWinnerSlot = -1;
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
		lastWinnerSlot = -1;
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
				lastWinnerSlot = (int)i;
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
				lastWinnerSlot = (int)i;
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
				lastWinnerSlot = (int)i;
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
				lastWinnerSlot = (int)i;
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
				lastWinnerSlot = (int)i;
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
				lastWinnerSlot = (int)i;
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
				lastWinnerSlot = (int)i;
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
				lastWinnerSlot = (int)i;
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

	// A used rectangle can only contribute when one of its edge coordinates lines
	// up exactly with one of the new node's edges, so consult the edge buckets.
	const std::vector<int> &leftBucket = edgeLeft[x + width];
	const std::vector<int> &rightBucket = edgeRight[x];
	const std::vector<int> &bottomBucket = edgeBottom[y + height];
	const std::vector<int> &topBucket = edgeTop[y];

	for (size_t k = 0; k < leftBucket.size(); ++k)
	{
		const Rect &r = usedRectangles[leftBucket[k]];
		score += CommonIntervalLength(r.y, r.y + r.height, y, y + height);
	}
	for (size_t k = 0; k < rightBucket.size(); ++k)
	{
		const Rect &r = usedRectangles[rightBucket[k]];
		score += CommonIntervalLength(r.y, r.y + r.height, y, y + height);
	}
	for (size_t k = 0; k < bottomBucket.size(); ++k)
	{
		const Rect &r = usedRectangles[bottomBucket[k]];
		score += CommonIntervalLength(r.x, r.x + r.width, x, x + width);
	}
	for (size_t k = 0; k < topBucket.size(); ++k)
	{
		const Rect &r = usedRectangles[topBucket[k]];
		score += CommonIntervalLength(r.x, r.x + r.width, x, x + width);
	}
	return score;
}

Rect MaxRectsBinPack::FindPositionForNewNodeContactPoint(int width, int height, int &bestContactScore) const
{
	Rect bestNode;
	memset(&bestNode, 0, sizeof(Rect));

	bestContactScore = -1;

	if (edgeBucketsDirty)
		const_cast<MaxRectsBinPack*>(this)->RebuildEdgeBuckets();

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
		// Note: intentionally not gated on binAllowFlip, matching the original code.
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
			freeRectId.push_back(MintFreeId());
			freeAlive.push_back(1);
		}

		// New node at the bottom side of the used node.
		if (usedNode.y + usedNode.height < freeNode.y + freeNode.height)
		{
			Rect newNode = freeNode;
			newNode.y = usedNode.y + usedNode.height;
			newNode.height = freeNode.y + freeNode.height - (usedNode.y + usedNode.height);
			freeRectangles.push_back(newNode);
			freeRectId.push_back(MintFreeId());
			freeAlive.push_back(1);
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
			freeRectId.push_back(MintFreeId());
			freeAlive.push_back(1);
		}

		// New node at the right side of the used node.
		if (usedNode.x + usedNode.width < freeNode.x + freeNode.width)
		{
			Rect newNode = freeNode;
			newNode.x = usedNode.x + usedNode.width;
			newNode.width = freeNode.x + freeNode.width - (usedNode.x + usedNode.width);
			freeRectangles.push_back(newNode);
			freeRectId.push_back(MintFreeId());
			freeAlive.push_back(1);
		}
	}

	return true;
}

void MaxRectsBinPack::PruneFreeList(size_t splitStart)
{
	/// Go through each pair and remove any rectangle that is redundant.
	/// Tombstones stand in for the original vector erasures: pair visitation order
	/// and the containment tie behavior (equal rects keep the later slot) are identical.
	///
	/// Incremental pruning: the entries below splitStart survived the previous prune,
	/// so they are pairwise non-containing and a pair whose upper index is below
	/// splitStart can never remove anything. Only pairs touching a freshly split
	/// rectangle (index >= splitStart) are examined; the comparisons themselves are
	/// unchanged.
	for(size_t i = 0; i < freeRectangles.size(); ++i)
	{
		if (!freeAlive[i])
			continue;
		size_t jbegin = std::max(i + 1, splitStart);
		for(size_t j = jbegin; j < freeRectangles.size(); ++j)
		{
			if (!freeAlive[j])
				continue;
			if (IsContainedIn(freeRectangles[i], freeRectangles[j]))
			{
				freeAlive[i] = 0;
				idAlive[freeRectId[i]] = 0;
				break;
			}
			if (IsContainedIn(freeRectangles[j], freeRectangles[i]))
			{
				freeAlive[j] = 0;
				idAlive[freeRectId[j]] = 0;
			}
		}
	}
}

void MaxRectsBinPack::CompactFreeList()
{
	size_t n = freeRectangles.size();
	size_t w = 0;
	for (size_t r = 0; r < n; ++r)
	{
		if (freeAlive[r])
		{
			if (w != r)
			{
				freeRectangles[w] = freeRectangles[r];
				freeRectId[w] = freeRectId[r];
			}
			freeAlive[w] = 1;
			++w;
		}
	}
	freeRectangles.resize(w);
	freeRectId.resize(w);
	freeAlive.resize(w);

	// Refresh id -> slot for every surviving id.
	for (size_t s = 0; s < w; ++s)
		slotById[freeRectId[s]] = (int)s;

	lastWinnerSlot = -1;
}

}
