/*
 * Tests for the YGNodeStyleSetCollapsed / YGNodeStyleGetCollapsed flex-item
 * collapse feature.
 *
 * A collapsed flex item stays in the tree but takes zero main-axis space,
 * margins and flex, and its subtree is laid out at zero size. The cross size
 * of the line it belonged to when every item still participated normally is
 * kept as its strut: any re-formed line that the item's zero-size position
 * lands on stays at least that tall.
 *
 * The cases are registered in the `task_cases` table in three groups,
 * normal / interaction / failure, as consumed by task_support/driver.c.
 */

#include <yoga/Yoga.h>

#include <cmath>
#include <cstddef>

#include "task_support/check.h"

namespace {

bool near(float actual, float expected) {
  return std::fabs(actual - expected) < 0.5f;
}

YGNodeRef box(float width, float height) {
  YGNodeRef node = YGNodeNew();
  YGNodeStyleSetWidth(node, width);
  YGNodeStyleSetHeight(node, height);
  YGNodeStyleSetFlexShrink(node, 0);
  return node;
}

// The four non-shrinking cards used by the cross-line example: 80x10, 40x10,
// 60x50 and 70x20, inserted in that order into a 100-wide row+wrap container.
struct WrapTree {
  YGNodeRef root;
  YGNodeRef first;
  YGNodeRef second;
  YGNodeRef third;
  YGNodeRef fourth;
};

WrapTree makeWrapTree(
    YGFlexDirection direction = YGFlexDirectionRow,
    YGWrap wrap = YGWrapWrap) {
  WrapTree tree;
  tree.root = YGNodeNew();
  if (direction == YGFlexDirectionRow ||
      direction == YGFlexDirectionRowReverse) {
    YGNodeStyleSetWidth(tree.root, 100);
  } else {
    YGNodeStyleSetHeight(tree.root, 100);
  }
  YGNodeStyleSetFlexDirection(tree.root, direction);
  YGNodeStyleSetFlexWrap(tree.root, wrap);
  YGNodeStyleSetAlignItems(tree.root, YGAlignFlexStart);

  tree.first = box(80, 10);
  tree.second = box(40, 10);
  tree.third = box(60, 50);
  tree.fourth = box(70, 20);
  YGNodeInsertChild(tree.root, tree.first, 0);
  YGNodeInsertChild(tree.root, tree.second, 1);
  YGNodeInsertChild(tree.root, tree.third, 2);
  YGNodeInsertChild(tree.root, tree.fourth, 3);
  return tree;
}

void freeTree(WrapTree& tree) {
  YGNodeFreeRecursive(tree.root);
}

void calculate(YGNodeRef node) {
  YGNodeCalculateLayout(node, YGUndefined, YGUndefined, YGDirectionLTR);
}

// ---------------------------------------------------------------------------
// normal group: ordinary layout and the documented cross-line example
// ---------------------------------------------------------------------------

// The flag defaults to false and a plain getter round-trips it.
int normalDefaultAndGetter() {
  YGNodeRef node = YGNodeNew();
  TASK_CHECK(YGNodeStyleGetCollapsed(node) == false);
  YGNodeStyleSetCollapsed(node, true);
  TASK_CHECK(YGNodeStyleGetCollapsed(node) == true);
  YGNodeStyleSetCollapsed(node, false);
  TASK_CHECK(YGNodeStyleGetCollapsed(node) == false);
  YGNodeFree(node);
  return 0;
}

// With nothing collapsed, the wrap tree keeps its ordinary three-line layout.
int normalUnchangedLayout() {
  WrapTree tree = makeWrapTree();
  calculate(tree.root);

  TASK_CHECK(near(YGNodeLayoutGetHeight(tree.root), 80));
  TASK_CHECK(near(YGNodeLayoutGetLeft(tree.third), 40));
  TASK_CHECK(near(YGNodeLayoutGetTop(tree.third), 10));
  TASK_CHECK(near(YGNodeLayoutGetTop(tree.fourth), 60));
  TASK_CHECK(YGNodeGetChildCount(tree.root) == 4);

  freeTree(tree);
  return 0;
}

// The cross-line example from the feature description.
int normalCrossLineCollapseExample() {
  WrapTree tree = makeWrapTree();

  // First a normal layout, so the original lines exist before collapsing.
  calculate(tree.root);
  TASK_CHECK(near(YGNodeLayoutGetHeight(tree.root), 80));

  YGNodeStyleSetCollapsed(tree.second, true);
  calculate(tree.root);

  // The second card is fully collapsed, and its subtree has zero size.
  TASK_CHECK(near(YGNodeLayoutGetWidth(tree.second), 0));
  TASK_CHECK(near(YGNodeLayoutGetHeight(tree.second), 0));
  TASK_CHECK(near(YGNodeLayoutGetLeft(tree.second), 0));
  TASK_CHECK(near(YGNodeLayoutGetTop(tree.second), 0));

  // Total cross size is 120, not the original 80.
  TASK_CHECK(near(YGNodeLayoutGetHeight(tree.root), 120));

  // The first line is kept 50 tall by the collapsed card's strut (the whole
  // original second line's height), not by the card's own 10-unit height.
  TASK_CHECK(near(YGNodeLayoutGetTop(tree.first), 0));
  TASK_CHECK(near(YGNodeLayoutGetTop(tree.third), 50));
  TASK_CHECK(near(YGNodeLayoutGetTop(tree.fourth), 100));

  // Visible cards keep their own sizes and main-axis positions.
  TASK_CHECK(near(YGNodeLayoutGetWidth(tree.first), 80));
  TASK_CHECK(near(YGNodeLayoutGetLeft(tree.third), 0));
  TASK_CHECK(near(YGNodeLayoutGetWidth(tree.third), 60));
  TASK_CHECK(near(YGNodeLayoutGetHeight(tree.third), 50));
  TASK_CHECK(near(YGNodeLayoutGetLeft(tree.fourth), 0));
  TASK_CHECK(near(YGNodeLayoutGetWidth(tree.fourth), 70));

  freeTree(tree);
  return 0;
}

// A collapsed card's whole subtree is zeroed, including an ordinary child,
// and neither its main-axis nor cross-axis margins reserve space.
int normalSubtreeZeroAndMarginsIgnored() {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);

  YGNodeRef collapsed = YGNodeNew();
  YGNodeStyleSetWidth(collapsed, 20);
  YGNodeStyleSetHeight(collapsed, 20);
  YGNodeStyleSetMargin(collapsed, YGEdgeLeft, 30);
  YGNodeStyleSetMargin(collapsed, YGEdgeTop, 15);
  YGNodeRef inner = box(8, 8);
  YGNodeInsertChild(collapsed, inner, 0);

  YGNodeRef visible = box(40, 10);
  YGNodeInsertChild(root, collapsed, 0);
  YGNodeInsertChild(root, visible, 1);

  YGNodeStyleSetCollapsed(collapsed, true);
  calculate(root);

  TASK_CHECK(near(YGNodeLayoutGetWidth(collapsed), 0));
  TASK_CHECK(near(YGNodeLayoutGetHeight(collapsed), 0));
  TASK_CHECK(near(YGNodeLayoutGetWidth(inner), 0));
  TASK_CHECK(near(YGNodeLayoutGetHeight(inner), 0));
  // The 30-unit leading margin does not push the visible card along the main
  // axis, and the 15-unit cross margin does not offset it.
  TASK_CHECK(near(YGNodeLayoutGetLeft(visible), 0));
  TASK_CHECK(near(YGNodeLayoutGetTop(visible), 0));

  YGNodeFreeRecursive(root);
  return 0;
}

// ---------------------------------------------------------------------------
// interaction group: directions, wrapping, flex, measure, cloning, dirtiness
// ---------------------------------------------------------------------------

// row-reverse together with wrap-reverse: cross sizes still hold and the
// cross axis is mirrored.
int interactionRowReverseWrapReverse() {
  WrapTree tree =
      makeWrapTree(YGFlexDirectionRowReverse, YGWrapWrapReverse);
  YGNodeStyleSetCollapsed(tree.second, true);
  calculate(tree.root);

  TASK_CHECK(near(YGNodeLayoutGetHeight(tree.root), 120));
  TASK_CHECK(near(YGNodeLayoutGetWidth(tree.second), 0));
  TASK_CHECK(near(YGNodeLayoutGetHeight(tree.second), 0));
  // wrap-reverse places the last line at the cross-start edge.
  TASK_CHECK(near(YGNodeLayoutGetTop(tree.fourth), 0));
  TASK_CHECK(near(YGNodeLayoutGetTop(tree.third), 20));
  TASK_CHECK(near(YGNodeLayoutGetTop(tree.first), 110));

  freeTree(tree);
  return 0;
}

// The column equivalents of the main/cross axes: the strut is the original
// line's width, carried to the line the zero-height item migrates onto.
int interactionColumnWrap() {
  // Main axis is vertical, so the heights mirror the row example's widths:
  // 80, 40, 60, 70; cross widths are 10, 10, 50, 20.
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetHeight(root, 100);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionColumn);
  YGNodeStyleSetFlexWrap(root, YGWrapWrap);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);

  YGNodeRef first = box(10, 80);
  YGNodeRef second = box(10, 40);
  YGNodeRef third = box(50, 60);
  YGNodeRef fourth = box(20, 70);
  YGNodeInsertChild(root, first, 0);
  YGNodeInsertChild(root, second, 1);
  YGNodeInsertChild(root, third, 2);
  YGNodeInsertChild(root, fourth, 3);

  calculate(root);
  // Original line widths are 10, 50 (second+third), 20.
  TASK_CHECK(near(YGNodeLayoutGetWidth(root), 80));

  YGNodeStyleSetCollapsed(second, true);
  calculate(root);

  // The second item's zero-height position migrates onto the first line, so
  // its 50-wide original-line strut keeps that line at width 50. Re-formed
  // lines are [first, second][third][fourth]: 50 + 50 + 20.
  TASK_CHECK(near(YGNodeLayoutGetWidth(root), 120));
  TASK_CHECK(near(YGNodeLayoutGetWidth(second), 0));
  TASK_CHECK(near(YGNodeLayoutGetHeight(second), 0));
  TASK_CHECK(near(YGNodeLayoutGetLeft(third), 50));
  TASK_CHECK(near(YGNodeLayoutGetLeft(fourth), 100));

  YGNodeFreeRecursive(root);
  return 0;
}

// Grow factors of visible items redistribute the freed main-axis space; the
// collapsed item takes none.
int interactionFlexGrowExcludesCollapsed() {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 40);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);

  YGNodeRef a = box(20, 10);
  YGNodeRef b = box(20, 10);
  YGNodeRef c = box(20, 10);
  YGNodeStyleSetFlexGrow(a, 1);
  YGNodeStyleSetFlexGrow(b, 1);
  YGNodeStyleSetFlexGrow(c, 1);
  YGNodeInsertChild(root, a, 0);
  YGNodeInsertChild(root, b, 1);
  YGNodeInsertChild(root, c, 2);

  YGNodeStyleSetCollapsed(b, true);
  calculate(root);

  TASK_CHECK(near(YGNodeLayoutGetWidth(a), 50));
  TASK_CHECK(near(YGNodeLayoutGetWidth(c), 50));
  TASK_CHECK(near(YGNodeLayoutGetWidth(b), 0));
  TASK_CHECK(near(YGNodeLayoutGetLeft(c), 50));

  YGNodeFreeRecursive(root);
  return 0;
}

struct Metrics {
  float width = 30;
  float height = 40;
  int calls = 0;
};

YGSize measureCallback(
    YGNodeConstRef node,
    float /*width*/,
    YGMeasureMode /*widthMode*/,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  Metrics& metrics = *static_cast<Metrics*>(YGNodeGetContext(node));
  metrics.calls++;
  return {metrics.width, metrics.height};
}

// A measured leaf nested inside a collapsed card is itself zeroed, while the
// card's original-line strut still sizes the row.
int interactionNestedMeasuredLeaf() {
  Metrics metrics;

  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetWidth(root, 200);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);

  YGNodeRef firstCard = box(120, 60);
  YGNodeRef collapsedCard = box(80, 90);
  YGNodeRef leaf = YGNodeNew();
  YGNodeSetContext(leaf, &metrics);
  YGNodeSetMeasureFunc(leaf, measureCallback);
  YGNodeInsertChild(collapsedCard, leaf, 0);
  YGNodeRef lastCard = box(50, 25);

  YGNodeInsertChild(root, firstCard, 0);
  YGNodeInsertChild(root, collapsedCard, 1);
  YGNodeInsertChild(root, lastCard, 2);

  calculate(root);
  TASK_CHECK(metrics.calls > 0);
  const int callsBeforeCollapse = metrics.calls;

  YGNodeStyleSetCollapsed(collapsedCard, true);
  calculate(root);

  TASK_CHECK(near(YGNodeLayoutGetWidth(collapsedCard), 0));
  TASK_CHECK(near(YGNodeLayoutGetHeight(collapsedCard), 0));
  TASK_CHECK(near(YGNodeLayoutGetWidth(leaf), 0));
  TASK_CHECK(near(YGNodeLayoutGetHeight(leaf), 0));
  // The single original line was 90 tall (the collapsed card's height); its
  // strut keeps the row that tall even though the remaining cards are shorter.
  TASK_CHECK(near(YGNodeLayoutGetHeight(root), 90));
  // Collapsing does not re-invoke the leaf's measure callback.
  TASK_CHECK(metrics.calls == callsBeforeCollapse);

  YGNodeFreeRecursive(root);
  return 0;
}

// Updating the content a measure callback depends on and marking the leaf
// dirty recomputes under the current constraints, and re-showing the card
// lays the subtree out again.
int interactionMeasureContentChangeAndReshow() {
  Metrics metrics;

  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetWidth(root, 200);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);

  YGNodeRef leaf = YGNodeNew();
  YGNodeSetContext(leaf, &metrics);
  YGNodeSetMeasureFunc(leaf, measureCallback);
  YGNodeRef other = box(40, 20);
  YGNodeInsertChild(root, leaf, 0);
  YGNodeInsertChild(root, other, 1);

  calculate(root);
  TASK_CHECK(near(YGNodeLayoutGetHeight(root), 40));
  const int callsAfterFirstLayout = metrics.calls;

  // An unchanged re-layout reuses the measurement cache.
  calculate(root);
  TASK_CHECK(metrics.calls == callsAfterFirstLayout);

  // New callback content plus an explicit dirty mark forces recomputation.
  metrics.height = 70;
  YGNodeMarkDirty(leaf);
  calculate(root);
  TASK_CHECK(metrics.calls > callsAfterFirstLayout);
  TASK_CHECK(near(YGNodeLayoutGetHeight(root), 70));

  // Collapsing zeroes the measured leaf; the strut reflects the current 70.
  YGNodeStyleSetCollapsed(leaf, true);
  calculate(root);
  TASK_CHECK(near(YGNodeLayoutGetWidth(leaf), 0));
  TASK_CHECK(near(YGNodeLayoutGetHeight(leaf), 0));
  TASK_CHECK(near(YGNodeLayoutGetHeight(root), 70));

  // Showing it again restores a real, current layout rather than the zeroed
  // result.
  YGNodeStyleSetCollapsed(leaf, false);
  calculate(root);
  TASK_CHECK(near(YGNodeLayoutGetWidth(leaf), 30));
  TASK_CHECK(near(YGNodeLayoutGetHeight(leaf), 70));
  TASK_CHECK(near(YGNodeLayoutGetHeight(root), 70));

  YGNodeFreeRecursive(root);
  return 0;
}

// A content-sized container (no fixed main-axis size) still excludes the
// collapsed item from its main content size while the strut drives its cross
// size, including when it is itself measured by a parent.
int interactionContentSizedContainer() {
  YGNodeRef outer = YGNodeNew();
  YGNodeStyleSetFlexDirection(outer, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(outer, YGAlignFlexStart);

  YGNodeRef inner = YGNodeNew();
  YGNodeStyleSetFlexDirection(inner, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(inner, YGAlignFlexStart);
  YGNodeRef visible = box(15, 12);
  YGNodeRef collapsed = box(25, 33);
  YGNodeInsertChild(inner, visible, 0);
  YGNodeInsertChild(inner, collapsed, 1);
  YGNodeStyleSetCollapsed(collapsed, true);
  YGNodeInsertChild(outer, inner, 0);

  calculate(outer);

  // The inner row's main content size is just the visible 15; its cross size
  // keeps the collapsed card's 33 through the strut.
  TASK_CHECK(near(YGNodeLayoutGetWidth(inner), 15));
  TASK_CHECK(near(YGNodeLayoutGetHeight(inner), 33));
  TASK_CHECK(near(YGNodeLayoutGetWidth(outer), 15));
  TASK_CHECK(near(YGNodeLayoutGetHeight(outer), 33));
  TASK_CHECK(near(YGNodeLayoutGetWidth(collapsed), 0));
  TASK_CHECK(near(YGNodeLayoutGetHeight(collapsed), 0));

  YGNodeFreeRecursive(outer);
  return 0;
}

// Node cloning and style copying both preserve the flag, and it can be read
// back afterwards.
int interactionCloneAndCopyStyle() {
  YGNodeRef source = box(10, 10);
  YGNodeStyleSetCollapsed(source, true);

  YGNodeRef clone = YGNodeClone(source);
  TASK_CHECK(YGNodeStyleGetCollapsed(clone) == true);

  YGNodeRef destination = YGNodeNew();
  TASK_CHECK(YGNodeStyleGetCollapsed(destination) == false);
  YGNodeCopyStyle(destination, source);
  TASK_CHECK(YGNodeStyleGetCollapsed(destination) == true);
  TASK_CHECK(YGNodeStyleGetCollapsed(source) == true);

  YGNodeFree(source);
  YGNodeFree(clone);
  YGNodeFree(destination);
  return 0;
}

int dirtiedCount = 0;
void dirtiedCallback(YGNodeConstRef /*node*/) {
  dirtiedCount++;
}

// Toggling the flag dirties the node and propagates to its owner, using the
// same mechanism as other style setters; setting the same value is a no-op.
int interactionDirtyPropagation() {
  dirtiedCount = 0;

  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetWidth(root, 100);
  YGNodeRef child = box(30, 30);
  YGNodeInsertChild(root, child, 0);
  YGNodeSetDirtiedFunc(root, dirtiedCallback);

  calculate(root);
  TASK_CHECK(YGNodeIsDirty(root) == false);

  YGNodeStyleSetCollapsed(child, true);
  TASK_CHECK(YGNodeIsDirty(root) == true);
  TASK_CHECK(YGNodeIsDirty(child) == true);
  TASK_CHECK(dirtiedCount >= 1);
  const int countAfterToggle = dirtiedCount;

  YGNodeStyleSetCollapsed(child, true);
  TASK_CHECK(dirtiedCount == countAfterToggle);

  YGNodeFreeRecursive(root);
  return 0;
}

// ---------------------------------------------------------------------------
// failure group: edge cases that must not be confused with collapse, plus
// cache-correctness across constraint changes and first-layout collapsing
// ---------------------------------------------------------------------------

// display: none still leaves no strut at all: it is a separate mechanism.
int failureDisplayNoneLeavesNoStrut() {
  WrapTree tree = makeWrapTree();
  YGNodeStyleSetDisplay(tree.second, YGDisplayNone);
  calculate(tree.root);

  TASK_CHECK(near(YGNodeLayoutGetWidth(tree.second), 0));
  TASK_CHECK(near(YGNodeLayoutGetHeight(tree.second), 0));
  // Removing the second card outright gives the ordinary two-visible-line
  // height of 80, with no preserved 50-unit line.
  TASK_CHECK(near(YGNodeLayoutGetHeight(tree.root), 80));
  TASK_CHECK(near(YGNodeLayoutGetLeft(tree.third), 0));
  TASK_CHECK(YGNodeGetChildCount(tree.root) == 4);

  freeTree(tree);
  return 0;
}

// The flag on an absolutely positioned item is ignored: it keeps its own
// positioning path.
int failureAbsoluteItemIgnoresFlag() {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 100);
  YGNodeRef inFlow = box(40, 40);
  YGNodeRef absolute = box(20, 20);
  YGNodeStyleSetPositionType(absolute, YGPositionTypeAbsolute);
  YGNodeStyleSetPosition(absolute, YGEdgeLeft, 7);
  YGNodeStyleSetPosition(absolute, YGEdgeTop, 9);
  YGNodeInsertChild(root, inFlow, 0);
  YGNodeInsertChild(root, absolute, 1);

  YGNodeStyleSetCollapsed(absolute, true);
  calculate(root);

  TASK_CHECK(near(YGNodeLayoutGetLeft(absolute), 7));
  TASK_CHECK(near(YGNodeLayoutGetTop(absolute), 9));
  TASK_CHECK(near(YGNodeLayoutGetWidth(absolute), 20));
  TASK_CHECK(near(YGNodeLayoutGetHeight(absolute), 20));

  YGNodeFreeRecursive(root);
  return 0;
}

// Repeatedly changing the container width recomputes the struts from the
// current constraints; no precomputed size, line number or zeroed result is
// reused as a valid layout.
int failureContinuousWidthChanges() {
  WrapTree tree = makeWrapTree();
  YGNodeStyleSetCollapsed(tree.second, true);

  struct Point {
    float width;
    float expectedHeight;
  };
  const Point points[] = {
      {100, 120},
      {120, 80},
      {160, 70},
      {90, 80},
      {250, 50},
      {100, 120},
  };
  for (const Point& point : points) {
    YGNodeStyleSetWidth(tree.root, point.width);
    calculate(tree.root);
    TASK_CHECK(near(YGNodeLayoutGetHeight(tree.root), point.expectedHeight));
    TASK_CHECK(near(YGNodeLayoutGetWidth(tree.second), 0));
    TASK_CHECK(near(YGNodeLayoutGetHeight(tree.second), 0));
  }

  freeTree(tree);
  return 0;
}

// Collapsing before the very first layout must still establish the strut from
// a normal participation probe, rather than reading unmeasured zero sizes.
int failureCollapsedBeforeFirstLayout() {
  WrapTree tree = makeWrapTree();
  YGNodeStyleSetCollapsed(tree.second, true);
  // No preceding layout call.
  calculate(tree.root);

  TASK_CHECK(near(YGNodeLayoutGetHeight(tree.root), 120));
  TASK_CHECK(near(YGNodeLayoutGetTop(tree.third), 50));
  TASK_CHECK(near(YGNodeLayoutGetTop(tree.fourth), 100));
  TASK_CHECK(near(YGNodeLayoutGetWidth(tree.second), 0));
  TASK_CHECK(near(YGNodeLayoutGetHeight(tree.second), 0));

  freeTree(tree);
  return 0;
}

// Toggling the same node back and forth always reflects the current flag,
// and re-showing restores the ordinary layout and the card's own size.
int failureCollapseToggleRestoresLayout() {
  WrapTree tree = makeWrapTree();

  YGNodeStyleSetCollapsed(tree.second, true);
  calculate(tree.root);
  TASK_CHECK(near(YGNodeLayoutGetHeight(tree.root), 120));
  TASK_CHECK(near(YGNodeLayoutGetWidth(tree.second), 0));

  YGNodeStyleSetCollapsed(tree.second, false);
  calculate(tree.root);
  TASK_CHECK(near(YGNodeLayoutGetHeight(tree.root), 80));
  TASK_CHECK(near(YGNodeLayoutGetWidth(tree.second), 40));
  TASK_CHECK(near(YGNodeLayoutGetHeight(tree.second), 10));
  TASK_CHECK(near(YGNodeLayoutGetTop(tree.third), 10));
  TASK_CHECK(near(YGNodeLayoutGetTop(tree.fourth), 60));

  YGNodeStyleSetCollapsed(tree.second, true);
  calculate(tree.root);
  TASK_CHECK(near(YGNodeLayoutGetHeight(tree.root), 120));
  TASK_CHECK(near(YGNodeLayoutGetWidth(tree.second), 0));

  freeTree(tree);
  return 0;
}

} // namespace

const struct task_case task_cases[] = {
    // normal
    {"normal", "default_and_getter", normalDefaultAndGetter},
    {"normal", "unchanged_layout", normalUnchangedLayout},
    {"normal", "cross_line_collapse_example", normalCrossLineCollapseExample},
    {"normal", "subtree_zero_and_margins_ignored",
     normalSubtreeZeroAndMarginsIgnored},

    // interaction
    {"interaction", "row_reverse_wrap_reverse",
     interactionRowReverseWrapReverse},
    {"interaction", "column_wrap", interactionColumnWrap},
    {"interaction", "flex_grow_excludes_collapsed",
     interactionFlexGrowExcludesCollapsed},
    {"interaction", "nested_measured_leaf", interactionNestedMeasuredLeaf},
    {"interaction", "measure_content_change_and_reshow",
     interactionMeasureContentChangeAndReshow},
    {"interaction", "content_sized_container",
     interactionContentSizedContainer},
    {"interaction", "clone_and_copy_style", interactionCloneAndCopyStyle},
    {"interaction", "dirty_propagation", interactionDirtyPropagation},

    // failure
    {"failure", "display_none_leaves_no_strut",
     failureDisplayNoneLeavesNoStrut},
    {"failure", "absolute_item_ignores_flag", failureAbsoluteItemIgnoresFlag},
    {"failure", "continuous_width_changes", failureContinuousWidthChanges},
    {"failure", "collapsed_before_first_layout",
     failureCollapsedBeforeFirstLayout},
    {"failure", "collapse_toggle_restores_layout",
     failureCollapseToggleRestoresLayout},
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
