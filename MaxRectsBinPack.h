/** @file MaxRectsBinPack.h
	@author Jukka Jyl�nki

	@brief Implements different bin packer algorithms that use the MAXRECTS data structure.

	This work is released to Public Domain, do whatever you want with it.
*/
#pragma once

#include <vector>

#include "Rect.h"

namespace rbp {

/** MaxRectsBinPack implements the MAXRECTS data structure and different bin packing algorithms that
	use this structure. */
class MaxRectsBinPack
{
public:
	/// Instantiates a bin of size (0,0). Call Init to create a new bin.
	MaxRectsBinPack();

	/// Instantiates a bin of the given size.
	/// @param allowFlip Specifies whether the packing algorithm is allowed to rotate the input rectangles by 90 degrees to consider a better placement.
	MaxRectsBinPack(int width, int height, bool allowFlip = true);

	/// (Re)initializes the packer to an empty bin of width x height units. Call whenever
	/// you need to restart with a new bin.
	void Init(int width, int height, bool allowFlip = true);

	/// Specifies the different heuristic rules that can be used when deciding where to place a new rectangle.
	enum FreeRectChoiceHeuristic
	{
		RectBestShortSideFit, ///< -BSSF: Positions the rectangle against the short side of a free rectangle into which it fits the best.
		RectBestLongSideFit, ///< -BLSF: Positions the rectangle against the long side of a free rectangle into which it fits the best.
		RectBestAreaFit, ///< -BAF: Positions the rectangle into the smallest free rect into which it fits.
		RectBottomLeftRule, ///< -BL: Does the Tetris placement.
		RectContactPointRule ///< -CP: Choosest the placement where the rectangle touches other rects as much as possible.
	};

	/// Inserts the given list of rectangles in an offline/batch mode, possibly rotated.
	/// @param rects The list of rectangles to insert. This vector will be destroyed in the process.
	/// @param dst [out] This list will contain the packed rectangles. The indices will not correspond to that of rects.
	/// @param method The rectangle placement rule to use when packing.
	void Insert(std::vector<RectSize> &rects, std::vector<Rect> &dst, FreeRectChoiceHeuristic method);

	/// Inserts a single rectangle into the bin, possibly rotated.
	Rect Insert(int width, int height, FreeRectChoiceHeuristic method);

	/// Computes the ratio of used surface area to the total bin area.
	float Occupancy() const;

private:
	int binWidth;
	int binHeight;

	bool binAllowFlip;

	std::vector<Rect> usedRectangles;
	std::vector<Rect> freeRectangles;

	// --- Performance-accelerated internal state. The placement algorithm and
	// every tie-breaking decision are unchanged; these only avoid redundant work. ---

	/// Monotonic counter bumped after each placement, once the free list has been
	/// split/pruned/compacted. Free rectangles born from a split are tagged with the
	/// generation of the placement that created them.
	unsigned int freeListGeneration;

	/// Stable identity of each free rectangle. Ids are never reused: splitting or
	/// pruning destroys the old id and mints fresh ids for the children, so a cached
	/// placement can be validated exactly by checking whether its winning id is alive.
	std::vector<unsigned int> freeRectId;
	/// idAlive[id] tells whether the free rectangle with that unique id still exists
	/// (indexed by id, so unaffected by slot compaction).
	std::vector<char> idAlive;
	/// Current slot of every live id, refreshed during compaction.
	std::vector<int> slotById;
	/// Ids in the order they were created. Combined with generationBirthOffset this
	/// lets incremental scoring touch only rectangles born after a cached evaluation.
	std::vector<unsigned int> birthOrder;
	/// generationBirthOffset[g] = number of ids born into generations <= g, i.e. the
	/// first birthOrder index whose rectangle was born after generation g.
	std::vector<size_t> generationBirthOffset;
	unsigned int nextFreeId;

	/// Index-based free-rectangle pruning. Instead of erasing elements from the
	/// vector (an O(n) memmove each), entries are tombstoned and compacted once.
	std::vector<char> freeAlive;

	/// Slot (within freeRectangles) of the winning rectangle of the last Find* call;
	/// -1 when nothing fit. Lets the id-aware scoring reuse the unchanged Find* code.
	mutable int lastWinnerSlot;

	/// Contact-point acceleration: used rectangles bucketed by each of their four
	/// edge coordinates, so ContactPointScoreNode only inspects rectangles that can
	/// actually contribute (an edge coordinate must line up exactly).
	std::vector<std::vector<int> > edgeLeft;   // bucket[used.x]            -> used indices
	std::vector<std::vector<int> > edgeRight;  // bucket[used.x+used.width]
	std::vector<std::vector<int> > edgeBottom; // bucket[used.y]
	std::vector<std::vector<int> > edgeTop;    // bucket[used.y+used.height]
	bool edgeBucketsDirty;
	void RebuildEdgeBuckets();

	/// Computes the placement score for placing the given rectangle with the given method.
	/// @param score1 [out] The primary placement score will be outputted here.
	/// @param score2 [out] The secondary placement score will be outputted here. This isu sed to break ties.
	/// @return This struct identifies where the rectangle would be placed if it were placed.
	Rect ScoreRect(int width, int height, FreeRectChoiceHeuristic method, int &score1, int &score2);

	/// Incremental variant of ScoreRect: re-evaluates the current best against only
	/// the free rectangles created after the entry's evaluated generation, applying
	/// exactly the same comparisons as the corresponding Find* routine so tie
	/// outcomes are unchanged. winnerId tracks the unique id of the winning slot.
	void ScoreRectIncremental(int width, int height, FreeRectChoiceHeuristic method,
		size_t birthCursor, int &score1, int &score2, Rect &node, unsigned int &winnerId);

	/// Allocates a unique id for a newly split free rectangle and records its birth.
	unsigned int MintFreeId();

	/// Full evaluation used when (re)building a cache entry; additionally reports the
	/// unique id of the winning free rectangle.
	Rect ScoreRectWithId(int width, int height, FreeRectChoiceHeuristic method,
		int &score1, int &score2, unsigned int &winnerId);

	/// Places the given rectangle into the bin.
	void PlaceRect(const Rect &node);

	/// Computes the placement score for the -CP variant.
	int ContactPointScoreNode(int x, int y, int width, int height) const;

	Rect FindPositionForNewNodeBottomLeft(int width, int height, int &bestY, int &bestX) const;
	Rect FindPositionForNewNodeBestShortSideFit(int width, int height, int &bestShortSideFit, int &bestLongSideFit) const;
	Rect FindPositionForNewNodeBestLongSideFit(int width, int height, int &bestShortSideFit, int &bestLongSideFit) const;
	Rect FindPositionForNewNodeBestAreaFit(int width, int height, int &bestAreaFit, int &bestShortSideFit) const;
	Rect FindPositionForNewNodeContactPoint(int width, int height, int &contactScore) const;

	/// @return True if the free node was split.
	bool SplitFreeNode(Rect freeNode, const Rect &usedNode);

	/// Goes through the free rectangle list and removes any redundant entries.
	/// splitStart is the slot at which rectangles produced by the current split
	/// begin; rectangles before it already formed a pruned (pairwise non-containing)
	/// list, so pairs entirely below splitStart need no re-check.
	void PruneFreeList(size_t splitStart);

	/// Tombstone-based split/prune bookkeeping shared by Insert and PlaceRect.
	void PlaceRectInternal(const Rect &node);
	/// Removes tombstoned free rectangles in a single pass.
	void CompactFreeList();
};

}
