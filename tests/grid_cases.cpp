/*
 * Demonstrates the explicit-placement grid layout wired into
 * YGNodeCalculateLayout: track-sized columns and rows, subgrid column
 * sharing across two levels, min-width and measure-content floors for fr
 * tracks, and independent tracks after leaving the share. Every check prints
 * the actual geometry on failure.
 */

#include <yoga/Yoga.h>

#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

namespace {

int g_failures = 0;

bool close(float a, float b) {
  return std::fabs(a - b) < 0.01f;
}

void checkGeom(
    const char* what,
    YGNodeConstRef node,
    float left,
    float top,
    float width,
    float height) {
  const float actualLeft = YGNodeLayoutGetLeft(node);
  const float actualTop = YGNodeLayoutGetTop(node);
  const float actualWidth = YGNodeLayoutGetWidth(node);
  const float actualHeight = YGNodeLayoutGetHeight(node);
  if (!close(actualLeft, left) || !close(actualTop, top) ||
      !close(actualWidth, width) || !close(actualHeight, height)) {
    std::cerr << "FAIL " << what << ": expected [left=" << left
              << " top=" << top << " width=" << width << " height=" << height
              << "] actual [left=" << actualLeft << " top=" << actualTop
              << " width=" << actualWidth << " height=" << actualHeight
              << "]\n";
    g_failures++;
  }
}

void checkFloat(const char* what, float actual, float expected) {
  if (!close(actual, expected)) {
    std::cerr << "FAIL " << what << ": expected " << expected << " actual "
              << actual << "\n";
    g_failures++;
  }
}

void checkTrue(const char* what, bool value) {
  if (!value) {
    std::cerr << "FAIL " << what << "\n";
    g_failures++;
  }
}

void collectGeometry(YGNodeRef node, std::vector<float>& out) {
  out.push_back(YGNodeLayoutGetLeft(node));
  out.push_back(YGNodeLayoutGetTop(node));
  out.push_back(YGNodeLayoutGetWidth(node));
  out.push_back(YGNodeLayoutGetHeight(node));
  for (size_t i = 0; i < YGNodeGetChildCount(node); i++) {
    collectGeometry(YGNodeGetChild(node, i), out);
  }
}

// Compares two trees node by node; used to check that a relayout after
// mutations matches a tree rebuilt from scratch in the new state.
void compareTrees(const char* what, YGNodeRef actual, YGNodeRef fresh) {
  std::vector<float> actualGeom;
  std::vector<float> freshGeom;
  collectGeometry(actual, actualGeom);
  collectGeometry(fresh, freshGeom);
  if (actualGeom.size() != freshGeom.size()) {
    std::cerr << "FAIL " << what << ": tree shapes differ\n";
    g_failures++;
    return;
  }
  static const char* kNames[] = {"left", "top", "width", "height"};
  for (size_t i = 0; i < actualGeom.size(); i++) {
    if (!close(actualGeom[i], freshGeom[i])) {
      std::cerr << "FAIL " << what << ": node " << i / 4 << " "
                << kNames[i % 4] << " expected " << freshGeom[i] << " actual "
                << actualGeom[i] << "\n";
      g_failures++;
    }
  }
}

void place(YGNodeRef node, int columnStart, int columnEnd, int rowStart, int rowEnd) {
  YGNodeStyleSetGridColumnStart(node, columnStart);
  YGNodeStyleSetGridColumnEnd(node, columnEnd);
  YGNodeStyleSetGridRowStart(node, rowStart);
  YGNodeStyleSetGridRowEnd(node, rowEnd);
}

YGNodeRef gridNode() {
  YGNodeRef node = YGNodeNew();
  YGNodeStyleSetDisplay(node, YGDisplayGrid);
  return node;
}

YGSize contentMeasure(
    YGNodeConstRef node,
    float width,
    YGMeasureMode widthMode,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  const float contentWidth = *static_cast<const float*>(YGNodeGetContext(node));
  return {widthMode == YGMeasureModeExactly ? width : contentWidth, 25};
}

// Basic explicit placement: points and fr columns, points rows, gaps, spans.
void testBasicExplicitLayout() {
  YGNodeRef root = gridNode();
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetGridTemplateColumnsCount(root, 3);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 80);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateColumn(root, 2, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateRowsCount(root, 2);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypePoints, 40);
  YGNodeStyleSetGridTemplateRow(root, 1, YGGridTrackTypePoints, 30);
  YGNodeStyleSetGap(root, YGGutterColumn, 10);
  YGNodeStyleSetGap(root, YGGutterRow, 5);

  YGNodeRef a = YGNodeNew();
  place(a, 1, 2, 1, 2);
  YGNodeRef b = YGNodeNew();
  place(b, 2, 3, 1, 2);
  YGNodeRef c = YGNodeNew();
  place(c, 3, 4, 1, 2);
  YGNodeRef d = YGNodeNew();
  place(d, 2, 4, 2, 3);
  YGNodeRef e = YGNodeNew();
  place(e, 1, 2, 2, 3);
  YGNodeStyleSetWidth(e, 50);
  YGNodeStyleSetHeight(e, 10);

  YGNodeInsertChild(root, a, 0);
  YGNodeInsertChild(root, b, 1);
  YGNodeInsertChild(root, c, 2);
  YGNodeInsertChild(root, d, 3);
  YGNodeInsertChild(root, e, 4);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // Columns: 80pt fixed, the two fr tracks share 300 - 80 - 2*10 = 200.
  checkGeom("basic: a stretches to its cell", a, 0, 0, 80, 40);
  checkGeom("basic: b on column 2, not in flex order", b, 90, 0, 100, 40);
  checkGeom("basic: c on column 3", c, 200, 0, 100, 40);
  checkGeom("basic: d spans columns 2-3 plus the inner gap", d, 90, 45, 210, 30);
  checkGeom("basic: e keeps its definite size", e, 0, 45, 50, 10);
  checkGeom("basic: root wraps its rows", root, 0, 0, 300, 75);
  YGNodeFreeRecursive(root);
}

// A column subgrid shares the parent tracks it spans; a subgrid inside it
// shares them again. Local line numbers restart at 1 on each level.
void testTwoLevelSubgridColumns() {
  YGNodeRef root = gridNode();
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetGridTemplateColumnsCount(root, 3);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 80);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateColumn(root, 2, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateRowsCount(root, 1);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypePoints, 40);
  YGNodeStyleSetGap(root, YGGutterColumn, 10);

  YGNodeRef sub = gridNode();
  YGNodeStyleSetGridSubgridColumns(sub, true);
  place(sub, 2, 4, 1, 2);
  // Own column template and gap are ignored while sharing.
  YGNodeStyleSetGridTemplateColumnsCount(sub, 2);
  YGNodeStyleSetGridTemplateColumn(sub, 0, YGGridTrackTypePoints, 9);
  YGNodeStyleSetGridTemplateColumn(sub, 1, YGGridTrackTypePoints, 9);
  YGNodeStyleSetGap(sub, YGGutterColumn, 4);
  // Rows stay the subgrid's own.
  YGNodeStyleSetGridTemplateRowsCount(sub, 2);
  YGNodeStyleSetGridTemplateRow(sub, 0, YGGridTrackTypePoints, 20);
  YGNodeStyleSetGridTemplateRow(sub, 1, YGGridTrackTypePoints, 20);

  YGNodeRef x = YGNodeNew();
  place(x, 1, 2, 1, 2);
  YGNodeRef y = YGNodeNew();
  place(y, 2, 3, 2, 3);

  YGNodeRef inner = gridNode();
  YGNodeStyleSetGridSubgridColumns(inner, true);
  place(inner, 1, 3, 1, 3);
  YGNodeStyleSetGridTemplateRowsCount(inner, 1);
  YGNodeStyleSetGridTemplateRow(inner, 0, YGGridTrackTypePoints, 10);
  YGNodeRef z = YGNodeNew();
  place(z, 2, 3, 1, 2);

  YGNodeInsertChild(root, sub, 0);
  YGNodeInsertChild(sub, x, 0);
  YGNodeInsertChild(sub, y, 1);
  YGNodeInsertChild(sub, inner, 2);
  YGNodeInsertChild(inner, z, 0);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  checkGeom("subgrid: sub spans parent columns 2-3", sub, 90, 0, 210, 40);
  checkGeom("subgrid: x in local column 1", x, 0, 0, 100, 20);
  checkGeom(
      "subgrid: y in local column 2 shares the parent gap", y, 110, 20, 100, 20);
  checkGeom("subgrid: inner spans both shared columns", inner, 0, 0, 210, 40);
  checkGeom("subgrid: z in inner's local column 2", z, 110, 0, 100, 10);
  YGNodeFreeRecursive(root);
}

// A minWidth leaf two subgrid levels down floors the parent fr column it maps
// to through the share.
void testMinWidthThroughTwoSubgridLevels() {
  YGNodeRef root = gridNode();
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetGridTemplateColumnsCount(root, 3);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 80);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateColumn(root, 2, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateRowsCount(root, 1);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypePoints, 40);
  YGNodeStyleSetGap(root, YGGutterColumn, 10);

  YGNodeRef sub = gridNode();
  YGNodeStyleSetGridSubgridColumns(sub, true);
  place(sub, 2, 4, 1, 2);
  YGNodeStyleSetGridTemplateRowsCount(sub, 1);
  YGNodeStyleSetGridTemplateRow(sub, 0, YGGridTrackTypePoints, 40);

  YGNodeRef inner = gridNode();
  YGNodeStyleSetGridSubgridColumns(inner, true);
  place(inner, 1, 3, 1, 2);
  YGNodeStyleSetGridTemplateRowsCount(inner, 1);
  YGNodeStyleSetGridTemplateRow(inner, 0, YGGridTrackTypePoints, 40);

  YGNodeRef leaf = YGNodeNew();
  YGNodeStyleSetMinWidth(leaf, 140);
  place(leaf, 1, 2, 1, 2);
  YGNodeRef sibling = YGNodeNew();
  place(sibling, 2, 3, 1, 2);

  YGNodeInsertChild(root, sub, 0);
  YGNodeInsertChild(sub, inner, 0);
  YGNodeInsertChild(inner, leaf, 0);
  YGNodeInsertChild(inner, sibling, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // The 140 floor travels inner -> sub -> root column 2: columns 80, 140, 60.
  checkGeom("two-level floor: leaf", leaf, 0, 0, 140, 40);
  checkGeom("two-level floor: sibling at local left 150", sibling, 150, 0, 60, 40);
  checkGeom("two-level floor: inner", inner, 0, 0, 210, 40);
  checkGeom("two-level floor: sub", sub, 90, 0, 210, 40);
  YGNodeFreeRecursive(root);
}

// The task's numeric example, including follow-up mutations of the same tree.
void testSubgridMinWidthNumbers() {
  YGNodeRef root = gridNode();
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetGridTemplateColumnsCount(root, 3);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 80);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateColumn(root, 2, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateRowsCount(root, 1);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypePoints, 40);
  YGNodeStyleSetGap(root, YGGutterColumn, 10);

  YGNodeRef sub = gridNode();
  YGNodeStyleSetGridSubgridColumns(sub, true);
  place(sub, 2, 4, 1, 2);
  YGNodeStyleSetGridTemplateRowsCount(sub, 1);
  YGNodeStyleSetGridTemplateRow(sub, 0, YGGridTrackTypePoints, 40);

  YGNodeRef leaf = YGNodeNew();
  place(leaf, 1, 2, 1, 2);
  YGNodeRef sibling = YGNodeNew();
  place(sibling, 2, 3, 1, 2);

  YGNodeInsertChild(root, sub, 0);
  YGNodeInsertChild(sub, leaf, 0);
  YGNodeInsertChild(sub, sibling, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // Initial: the shared columns start at 100, 100; local column 2 at 110.
  checkGeom("numbers: initial leaf", leaf, 0, 0, 100, 40);
  checkGeom("numbers: initial sibling", sibling, 110, 0, 100, 40);

  // minWidth 140 on the leaf: root columns become 80, 140, 60.
  YGNodeStyleSetMinWidth(leaf, 140);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  checkGeom("numbers: leaf at its floor", leaf, 0, 0, 140, 40);
  checkGeom("numbers: sibling local left 150", sibling, 150, 0, 60, 40);
  checkGeom("numbers: sub still spans lines 2-4", sub, 90, 0, 210, 40);

  // Widening the root to 600 grows the fr tracks past the floor: 80, 250, 250.
  YGNodeStyleSetWidth(root, 600);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  checkGeom("numbers: leaf stretched past floor", leaf, 0, 0, 250, 40);
  checkGeom("numbers: sibling after widen", sibling, 260, 0, 250, 40);
  checkGeom("numbers: sub after widen", sub, 90, 0, 510, 40);

  // minWidth 300 exceeds the fair share: columns 80, 300, 200.
  YGNodeStyleSetMinWidth(leaf, 300);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  checkGeom("numbers: leaf frozen at floor", leaf, 0, 0, 300, 40);
  checkGeom("numbers: sibling keeps the rest", sibling, 310, 0, 200, 40);

  // Back to no floor: equal shares again.
  YGNodeStyleSetMinWidth(leaf, 0);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  checkGeom("numbers: leaf back to share", leaf, 0, 0, 250, 40);
  checkGeom("numbers: sibling back to share", sibling, 260, 0, 250, 40);
  YGNodeFreeRecursive(root);
}

// Floors that together exceed the available width are kept; the grid
// overflows instead of producing negative tracks.
void testOverflowKeepsFloors() {
  YGNodeRef root = gridNode();
  YGNodeStyleSetWidth(root, 200);
  YGNodeStyleSetGridTemplateColumnsCount(root, 2);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 100);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateRowsCount(root, 1);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypePoints, 40);

  YGNodeRef leaf = YGNodeNew();
  YGNodeStyleSetMinWidth(leaf, 150);
  place(leaf, 2, 3, 1, 2);
  YGNodeInsertChild(root, leaf, 0);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  checkGeom("overflow: leaf keeps its floor", leaf, 100, 0, 150, 40);
  checkTrue("overflow: no negative width", YGNodeLayoutGetWidth(leaf) >= 0);
  checkTrue("overflow: reported", YGNodeLayoutGetHadOverflow(root));
  YGNodeFreeRecursive(root);
}

// An explicit minmax lower bound floors an fr track like content does.
void testMinMaxLowerBound() {
  YGNodeRef root = gridNode();
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetGridTemplateColumnsCount(root, 2);
  YGNodeStyleSetGridTemplateColumnMinMax(
      root, 0, YGGridTrackTypePoints, 120, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateRowsCount(root, 1);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypePoints, 40);

  YGNodeRef a = YGNodeNew();
  place(a, 1, 2, 1, 2);
  YGNodeRef b = YGNodeNew();
  place(b, 2, 3, 1, 2);
  YGNodeInsertChild(root, a, 0);
  YGNodeInsertChild(root, b, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  checkGeom("minmax: a above its bound", a, 0, 0, 150, 40);
  checkGeom("minmax: b gets the rest", b, 150, 0, 150, 40);

  YGNodeStyleSetMinWidth(a, 200);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  checkGeom("minmax: content raises past the bound", a, 0, 0, 200, 40);
  checkGeom("minmax: b shrinks", b, 200, 0, 100, 40);

  YGNodeStyleSetMinWidth(a, 100);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  checkGeom("minmax: bound still applies", a, 0, 0, 150, 40);
  checkGeom("minmax: b restored", b, 150, 0, 150, 40);
  YGNodeFreeRecursive(root);
}

// The fr floor also follows the width a measure callback reports when width
// is unconstrained, and tracks it as the callback is dirtied.
void testMeasureContentWidthFloorsFr() {
  YGNodeRef root = gridNode();
  YGNodeStyleSetWidth(root, 400);
  YGNodeStyleSetGridTemplateColumnsCount(root, 2);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateRowsCount(root, 1);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypePoints, 40);

  float contentWidth = 120;
  YGNodeRef leaf = YGNodeNew();
  YGNodeSetContext(leaf, &contentWidth);
  YGNodeSetMeasureFunc(leaf, contentMeasure);
  place(leaf, 1, 2, 1, 2);
  YGNodeRef sibling = YGNodeNew();
  place(sibling, 2, 3, 1, 2);
  YGNodeInsertChild(root, leaf, 0);
  YGNodeInsertChild(root, sibling, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  checkGeom("measure: share above content", leaf, 0, 0, 200, 40);
  checkGeom("measure: sibling share", sibling, 200, 0, 200, 40);

  contentWidth = 300;
  YGNodeMarkDirty(leaf);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  checkGeom("measure: content becomes the floor", leaf, 0, 0, 300, 40);
  checkGeom("measure: sibling shrinks", sibling, 300, 0, 100, 40);
  YGNodeFreeRecursive(root);
}

// Turning the subgrid flag off makes the grid resolve its own template again.
void testExitSharingUsesOwnTracks() {
  YGNodeRef root = gridNode();
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetGridTemplateColumnsCount(root, 3);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 80);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateColumn(root, 2, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateRowsCount(root, 1);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypePoints, 40);
  YGNodeStyleSetGap(root, YGGutterColumn, 10);

  YGNodeRef sub = gridNode();
  YGNodeStyleSetGridSubgridColumns(sub, true);
  place(sub, 2, 4, 1, 2);
  YGNodeStyleSetGridTemplateColumnsCount(sub, 2);
  YGNodeStyleSetGridTemplateColumn(sub, 0, YGGridTrackTypePoints, 50);
  YGNodeStyleSetGridTemplateColumn(sub, 1, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGap(sub, YGGutterColumn, 4);
  YGNodeStyleSetGridTemplateRowsCount(sub, 1);
  YGNodeStyleSetGridTemplateRow(sub, 0, YGGridTrackTypePoints, 40);

  YGNodeRef leaf = YGNodeNew();
  place(leaf, 2, 3, 1, 2);
  YGNodeInsertChild(root, sub, 0);
  YGNodeInsertChild(sub, leaf, 0);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  checkGeom("exit: shared local column 2", leaf, 110, 0, 100, 40);

  YGNodeStyleSetGridSubgridColumns(sub, false);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  checkGeom("exit: sub keeps its area", sub, 90, 0, 210, 40);
  checkGeom("exit: own tracks and gap apply", leaf, 54, 0, 156, 40);
  YGNodeFreeRecursive(root);
}

// A nested grid without the subgrid flag resolves its own template columns.
void testPlainNestedGridUsesOwnTracks() {
  YGNodeRef root = gridNode();
  YGNodeStyleSetWidth(root, 250);
  YGNodeStyleSetGridTemplateColumnsCount(root, 1);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 200);
  YGNodeStyleSetGridTemplateRowsCount(root, 1);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypePoints, 50);

  YGNodeRef child = gridNode();
  place(child, 1, 2, 1, 2);
  YGNodeStyleSetGridTemplateColumnsCount(child, 2);
  YGNodeStyleSetGridTemplateColumn(child, 0, YGGridTrackTypePoints, 60);
  YGNodeStyleSetGridTemplateColumn(child, 1, YGGridTrackTypePoints, 40);
  YGNodeStyleSetGridTemplateRowsCount(child, 1);
  YGNodeStyleSetGridTemplateRow(child, 0, YGGridTrackTypePoints, 20);

  YGNodeRef grandchild = YGNodeNew();
  place(grandchild, 2, 3, 1, 2);
  YGNodeInsertChild(root, child, 0);
  YGNodeInsertChild(child, grandchild, 0);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  checkGeom("nested: child stretches to its cell", child, 0, 0, 200, 50);
  checkGeom("nested: grandchild on child's own track", grandchild, 60, 0, 40, 20);
  YGNodeFreeRecursive(root);
}

// A display: none subtree contributes no track floor until shown again.
void testDisplayNoneContributesNothing() {
  YGNodeRef root = gridNode();
  YGNodeStyleSetWidth(root, 200);
  YGNodeStyleSetGridTemplateColumnsCount(root, 2);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateRowsCount(root, 1);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypePoints, 40);

  YGNodeRef hidden = YGNodeNew();
  YGNodeStyleSetDisplay(hidden, YGDisplayNone);
  YGNodeStyleSetMinWidth(hidden, 150);
  place(hidden, 1, 2, 1, 2);
  YGNodeRef shown = YGNodeNew();
  place(shown, 2, 3, 1, 2);
  YGNodeInsertChild(root, hidden, 0);
  YGNodeInsertChild(root, shown, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  checkGeom("display none: zeroed out", hidden, 0, 0, 0, 0);
  checkGeom("display none: no floor from it", shown, 100, 0, 100, 40);

  YGNodeStyleSetDisplay(hidden, YGDisplayFlex);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  checkGeom("display none: floor applies once shown", hidden, 0, 0, 150, 40);
  checkGeom("display none: sibling shrinks", shown, 150, 0, 50, 40);
  YGNodeFreeRecursive(root);
}

// The new flag survives style copies and node clones, and defaults to false.
void testStyleCopyAndCloneKeepTheFlag() {
  YGNodeRef node = YGNodeNew();
  checkTrue("flag: defaults to false", !YGNodeStyleGetGridSubgridColumns(node));
  YGNodeStyleSetGridSubgridColumns(node, true);
  checkTrue("flag: set", YGNodeStyleGetGridSubgridColumns(node));

  YGNodeRef copied = YGNodeNew();
  YGNodeCopyStyle(copied, node);
  checkTrue("flag: copied", YGNodeStyleGetGridSubgridColumns(copied));

  YGNodeRef cloned = YGNodeClone(node);
  checkTrue("flag: cloned", YGNodeStyleGetGridSubgridColumns(cloned));

  YGNodeStyleSetGridSubgridColumns(node, false);
  checkTrue("flag: reset", !YGNodeStyleGetGridSubgridColumns(node));
  checkTrue("flag: copy unaffected", YGNodeStyleGetGridSubgridColumns(copied));
  YGNodeFree(node);
  YGNodeFree(copied);
  YGNodeFree(cloned);
}

// Grids compose with the existing behaviors: a grid can be a flex item, and
// absolute children of a grid still position by their insets.
void testFlexAndAbsoluteInterop() {
  YGNodeRef flexRoot = YGNodeNew();
  YGNodeStyleSetFlexDirection(flexRoot, YGFlexDirectionRow);
  YGNodeStyleSetWidth(flexRoot, 500);
  YGNodeStyleSetHeight(flexRoot, 100);

  YGNodeRef grid = gridNode();
  YGNodeStyleSetFlexGrow(grid, 1);
  YGNodeStyleSetGridTemplateColumnsCount(grid, 2);
  YGNodeStyleSetGridTemplateColumn(grid, 0, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateColumn(grid, 1, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateRowsCount(grid, 1);
  YGNodeStyleSetGridTemplateRow(grid, 0, YGGridTrackTypePoints, 40);
  YGNodeRef item = YGNodeNew();
  place(item, 2, 3, 1, 2);
  YGNodeInsertChild(flexRoot, grid, 0);
  YGNodeInsertChild(grid, item, 0);
  YGNodeCalculateLayout(flexRoot, YGUndefined, YGUndefined, YGDirectionLTR);

  checkGeom("interop: grid as a flex item", grid, 0, 0, 500, 100);
  checkGeom("interop: item on its track", item, 250, 0, 250, 40);
  YGNodeFreeRecursive(flexRoot);

  YGNodeRef root = gridNode();
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetHeight(root, 200);
  YGNodeStyleSetGridTemplateColumnsCount(root, 3);
  for (size_t i = 0; i < 3; i++) {
    YGNodeStyleSetGridTemplateColumn(root, i, YGGridTrackTypePoints, 100);
  }
  YGNodeStyleSetGridTemplateRowsCount(root, 2);
  for (size_t i = 0; i < 2; i++) {
    YGNodeStyleSetGridTemplateRow(root, i, YGGridTrackTypePoints, 100);
  }
  YGNodeRef inFlow = YGNodeNew();
  place(inFlow, 1, 2, 1, 2);
  YGNodeRef abs = YGNodeNew();
  YGNodeStyleSetPositionType(abs, YGPositionTypeAbsolute);
  YGNodeStyleSetPosition(abs, YGEdgeLeft, 10);
  YGNodeStyleSetPosition(abs, YGEdgeTop, 20);
  YGNodeStyleSetWidth(abs, 50);
  YGNodeStyleSetHeight(abs, 30);
  YGNodeInsertChild(root, inFlow, 0);
  YGNodeInsertChild(root, abs, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  checkGeom("interop: in-flow item undisturbed", inFlow, 0, 0, 100, 100);
  checkGeom("interop: absolute child by insets", abs, 10, 20, 50, 30);
  YGNodeFreeRecursive(root);
}

// The shared tracks a subgrid sees can change while its spanned area width
// stays the same; the subgrid must not reuse its previous layout then.
void testSharedTracksChangeAtSameSpanWidth() {
  YGNodeRef root = gridNode();
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetGridTemplateColumnsCount(root, 3);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateColumn(root, 2, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateRowsCount(root, 1);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypePoints, 40);

  YGNodeRef sub = gridNode();
  YGNodeStyleSetGridSubgridColumns(sub, true);
  place(sub, 1, 3, 1, 2);
  YGNodeStyleSetGridTemplateRowsCount(sub, 1);
  YGNodeStyleSetGridTemplateRow(sub, 0, YGGridTrackTypePoints, 40);
  YGNodeRef leaf = YGNodeNew();
  place(leaf, 2, 3, 1, 2);

  // Sibling items overlapping the subgrid's columns floor the outer tracks.
  YGNodeRef x = YGNodeNew();
  YGNodeStyleSetMinWidth(x, 150);
  place(x, 1, 2, 1, 2);
  YGNodeRef y = YGNodeNew();
  YGNodeStyleSetMinWidth(y, 150);
  place(y, 3, 4, 1, 2);

  YGNodeInsertChild(root, sub, 0);
  YGNodeInsertChild(sub, leaf, 0);
  YGNodeInsertChild(root, x, 1);
  YGNodeInsertChild(root, y, 2);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // Columns 150, 0, 150: the subgrid's local column 2 starts at 150.
  checkGeom("stale: leaf before", leaf, 150, 0, 0, 40);
  checkGeom("stale: sub before", sub, 0, 0, 150, 40);

  // Columns become 75, 75, 150: the span still sums to 150, but the shared
  // tracks inside it moved.
  YGNodeStyleSetMinWidth(x, 0);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  checkGeom("stale: sub keeps its span width", sub, 0, 0, 150, 40);
  checkGeom("stale: leaf follows the shared track", leaf, 75, 0, 75, 40);
  YGNodeFreeRecursive(root);
}

// Rows left undeclared size to their content.
void testAutoRowsSizeToContent() {
  YGNodeRef root = gridNode();
  YGNodeStyleSetWidth(root, 200);
  YGNodeStyleSetGridTemplateColumnsCount(root, 2);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypeFr, 1);

  YGNodeRef a = YGNodeNew();
  YGNodeStyleSetHeight(a, 30);
  place(a, 1, 2, 1, 2);
  float contentWidth = 60;
  YGNodeRef b = YGNodeNew();
  YGNodeSetContext(b, &contentWidth);
  YGNodeSetMeasureFunc(b, contentMeasure);
  place(b, 2, 3, 1, 2);
  YGNodeInsertChild(root, a, 0);
  YGNodeInsertChild(root, b, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  checkGeom("auto row: definite height wins", a, 0, 0, 100, 30);
  checkGeom("auto row: measured child stretches to the row", b, 100, 0, 100, 30);
  checkGeom("auto row: root wraps the row", root, 0, 0, 200, 30);
  YGNodeFreeRecursive(root);
}

// The subgrid flag is inert when the parent is not a grid container.
void testSubgridFlagUnderNonGridParent() {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef sub = gridNode();
  YGNodeStyleSetGridSubgridColumns(sub, true);
  YGNodeStyleSetGridTemplateColumnsCount(sub, 2);
  YGNodeStyleSetGridTemplateColumn(sub, 0, YGGridTrackTypePoints, 60);
  YGNodeStyleSetGridTemplateColumn(sub, 1, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateRowsCount(sub, 1);
  YGNodeStyleSetGridTemplateRow(sub, 0, YGGridTrackTypePoints, 40);
  YGNodeRef leaf = YGNodeNew();
  place(leaf, 2, 3, 1, 2);
  YGNodeInsertChild(root, sub, 0);
  YGNodeInsertChild(sub, leaf, 0);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  checkGeom("non-grid parent: sub as a flex item", sub, 0, 0, 300, 40);
  checkGeom("non-grid parent: own tracks apply", leaf, 60, 0, 240, 40);
  YGNodeFreeRecursive(root);
}

// A tree parameterized by the states the mutation test walks through: root
// width, the leaf's minWidth, the measured leaf's content width, and whether
// the middle grid shares columns.
struct SharedTree {
  YGNodeRef root;
  YGNodeRef sub;
  YGNodeRef leaf;
  YGNodeRef measured;
  float* contentWidth;
};

SharedTree buildSharedTree(
    float rootWidth,
    float leafMinWidth,
    float measuredWidth,
    bool subgrid) {
  SharedTree tree{};
  tree.root = gridNode();
  YGNodeStyleSetWidth(tree.root, rootWidth);
  YGNodeStyleSetGridTemplateColumnsCount(tree.root, 3);
  YGNodeStyleSetGridTemplateColumn(tree.root, 0, YGGridTrackTypePoints, 80);
  YGNodeStyleSetGridTemplateColumn(tree.root, 1, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateColumn(tree.root, 2, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateRowsCount(tree.root, 1);
  YGNodeStyleSetGridTemplateRow(tree.root, 0, YGGridTrackTypePoints, 40);
  YGNodeStyleSetGap(tree.root, YGGutterColumn, 10);

  tree.sub = gridNode();
  YGNodeStyleSetGridSubgridColumns(tree.sub, subgrid);
  place(tree.sub, 2, 4, 1, 2);
  // Own template, used only when not sharing.
  YGNodeStyleSetGridTemplateColumnsCount(tree.sub, 2);
  YGNodeStyleSetGridTemplateColumn(tree.sub, 0, YGGridTrackTypePoints, 50);
  YGNodeStyleSetGridTemplateColumn(tree.sub, 1, YGGridTrackTypeFr, 1);
  YGNodeStyleSetGridTemplateRowsCount(tree.sub, 1);
  YGNodeStyleSetGridTemplateRow(tree.sub, 0, YGGridTrackTypePoints, 40);

  tree.leaf = YGNodeNew();
  YGNodeStyleSetMinWidth(tree.leaf, leafMinWidth);
  place(tree.leaf, 1, 2, 1, 2);

  tree.measured = YGNodeNew();
  tree.contentWidth = new float(measuredWidth);
  YGNodeSetContext(tree.measured, tree.contentWidth);
  YGNodeSetMeasureFunc(tree.measured, contentMeasure);
  place(tree.measured, 2, 3, 1, 2);

  YGNodeInsertChild(tree.root, tree.sub, 0);
  YGNodeInsertChild(tree.sub, tree.leaf, 0);
  YGNodeInsertChild(tree.sub, tree.measured, 1);
  YGNodeCalculateLayout(tree.root, YGUndefined, YGUndefined, YGDirectionLTR);
  return tree;
}

void freeSharedTree(SharedTree& tree) {
  YGNodeFreeRecursive(tree.root);
  delete tree.contentWidth;
}

// Relayout after changing the root width, a descendant's minWidth, a dirtied
// measure node's content, or the subgrid flag must match a tree rebuilt from
// scratch in that state.
void testMutationsMatchFreshTrees() {
  SharedTree tree = buildSharedTree(300, 0, 60, true);
  checkGeom("mutate: initial leaf", tree.leaf, 0, 0, 100, 40);
  checkGeom("mutate: initial measured", tree.measured, 110, 0, 100, 40);

  // Change root width, descendant minWidth, and dirtied measure content.
  YGNodeStyleSetWidth(tree.root, 400);
  YGNodeStyleSetMinWidth(tree.leaf, 200);
  *tree.contentWidth = 90;
  YGNodeMarkDirty(tree.measured);
  YGNodeCalculateLayout(tree.root, YGUndefined, YGUndefined, YGDirectionLTR);
  {
    SharedTree fresh = buildSharedTree(400, 200, 90, true);
    compareTrees("mutate: width+minWidth+measure", tree.root, fresh.root);
    checkGeom("mutate: leaf frozen at 200", tree.leaf, 0, 0, 200, 40);
    checkGeom("mutate: measured column", tree.measured, 210, 0, 100, 40);
    freeSharedTree(fresh);
  }

  // Leave the share: the subgrid resolves its own template.
  YGNodeStyleSetGridSubgridColumns(tree.sub, false);
  YGNodeCalculateLayout(tree.root, YGUndefined, YGUndefined, YGDirectionLTR);
  {
    SharedTree fresh = buildSharedTree(400, 200, 90, false);
    compareTrees("mutate: exited sharing", tree.root, fresh.root);
    checkGeom("mutate: own first column", tree.leaf, 0, 0, 200, 40);
    checkGeom("mutate: own fr column", tree.measured, 50, 0, 260, 40);
    freeSharedTree(fresh);
  }

  // Re-enter the share: identical to the shared tree again.
  YGNodeStyleSetGridSubgridColumns(tree.sub, true);
  YGNodeCalculateLayout(tree.root, YGUndefined, YGUndefined, YGDirectionLTR);
  {
    SharedTree fresh = buildSharedTree(400, 200, 90, true);
    compareTrees("mutate: re-entered sharing", tree.root, fresh.root);
    freeSharedTree(fresh);
  }

  // Repeating the same layout changes nothing, including caller styles.
  std::vector<float> before;
  collectGeometry(tree.root, before);
  YGNodeCalculateLayout(tree.root, YGUndefined, YGUndefined, YGDirectionLTR);
  YGNodeCalculateLayout(tree.root, YGUndefined, YGUndefined, YGDirectionLTR);
  std::vector<float> after;
  collectGeometry(tree.root, after);
  checkTrue("mutate: repeated layout is stable", before == after);
  checkTrue(
      "mutate: subgrid flag untouched",
      YGNodeStyleGetGridSubgridColumns(tree.sub));
  checkFloat("mutate: column start untouched", YGNodeStyleGetGridColumnStart(tree.sub), 2);
  checkFloat("mutate: column end untouched", YGNodeStyleGetGridColumnEnd(tree.sub), 4);
  checkFloat("mutate: root width untouched", YGNodeStyleGetWidth(tree.root).value, 400);

  freeSharedTree(tree);
}

} // namespace

int main() {
  struct {
    const char* name;
    void (*fn)();
  } cases[] = {
      {"basic explicit layout", testBasicExplicitLayout},
      {"two-level subgrid columns", testTwoLevelSubgridColumns},
      {"min-width through two subgrid levels", testMinWidthThroughTwoSubgridLevels},
      {"subgrid min-width numbers", testSubgridMinWidthNumbers},
      {"overflow keeps floors", testOverflowKeepsFloors},
      {"minmax lower bound", testMinMaxLowerBound},
      {"measure content floors fr", testMeasureContentWidthFloorsFr},
      {"exit sharing uses own tracks", testExitSharingUsesOwnTracks},
      {"plain nested grid uses own tracks", testPlainNestedGridUsesOwnTracks},
      {"display none contributes nothing", testDisplayNoneContributesNothing},
      {"style copy and clone keep the flag", testStyleCopyAndCloneKeepTheFlag},
      {"flex and absolute interop", testFlexAndAbsoluteInterop},
      {"shared tracks change at same span width", testSharedTracksChangeAtSameSpanWidth},
      {"auto rows size to content", testAutoRowsSizeToContent},
      {"subgrid flag under non-grid parent", testSubgridFlagUnderNonGridParent},
      {"mutations match fresh trees", testMutationsMatchFreshTrees},
  };
  for (const auto& c : cases) {
    const int before = g_failures;
    c.fn();
    if (g_failures == before) {
      std::cout << "PASS " << c.name << "\n";
    } else {
      std::cout << "FAILED " << c.name << "\n";
    }
  }
  if (g_failures != 0) {
    std::cerr << g_failures << " check(s) failed\n";
  } else {
    std::cout << "ALL GRID CASES PASS\n";
  }
  assert(g_failures == 0 && "grid_cases failed");
  return g_failures == 0 ? 0 : 1;
}
