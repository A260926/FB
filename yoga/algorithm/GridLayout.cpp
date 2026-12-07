/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <yoga/algorithm/GridLayout.h>

#include <algorithm>
#include <vector>

#include <yoga/algorithm/AbsoluteLayout.h>
#include <yoga/algorithm/BoundAxis.h>
#include <yoga/algorithm/CalculateLayout.h>
#include <yoga/numeric/Comparison.h>
#include <yoga/style/GridTrack.h>

namespace facebook::yoga {

namespace {

// A half-open range of track indices [start, end) that a grid item occupies.
struct TrackRange {
  size_t start;
  size_t end;

  size_t span() const {
    return end - start;
  }
};

// Resolved track sizes along one axis, plus the line offsets from the
// container's content origin (one more offset than there are tracks).
struct TrackAxis {
  std::vector<float> sizes;
  std::vector<float> offsets;
};

// Resolves a pair of 1-based grid line styles to a track range, clamped into
// the declared tracks. Placement is explicit: an auto end starts at the first
// track, or spans a single track from the other, definite end.
TrackRange resolveTrackRange(
    const GridLine& start,
    const GridLine& end,
    size_t trackCount) {
  const long maxLine = static_cast<long>(trackCount) + 1;
  long startLine = 1;
  long endLine = 2;
  if (start.isInteger() && end.isSpan()) {
    startLine = start.integer;
    endLine = startLine + end.integer;
  } else if (end.isInteger() && start.isSpan()) {
    endLine = end.integer;
    startLine = endLine - start.integer;
  } else {
    startLine = start.isInteger() ? start.integer : 1;
    endLine = end.isInteger() ? end.integer : startLine + 1;
    if (endLine < startLine) {
      std::swap(startLine, endLine);
    }
    if (endLine == startLine) {
      endLine = startLine + 1;
    }
  }
  startLine = std::clamp(startLine, 1L, maxLine);
  endLine = std::clamp(endLine, 1L, maxLine);
  if (endLine <= startLine) {
    startLine = maxLine - 1;
    endLine = maxLine;
  }
  return {static_cast<size_t>(startLine - 1), static_cast<size_t>(endLine - 1)};
}

bool isColumnSubgrid(const yoga::Node* node) {
  return node->style().display() == Display::Grid &&
      node->style().gridSubgridColumns();
}

float resolveSizingLength(
    const StyleSizeLength& length,
    float referenceLength) {
  return length.resolve(referenceLength).unwrapOrDefault(0.0f);
}

std::vector<float> lineOffsets(const std::vector<float>& sizes, float gap) {
  std::vector<float> offsets(sizes.size() + 1, 0.0f);
  for (size_t i = 0; i < sizes.size(); i++) {
    offsets[i + 1] = offsets[i] + sizes[i] + gap;
  }
  return offsets;
}

// The smallest width a grid item can take, used as the floor of flexible
// column tracks: its definite sizes, or the content width its measure
// callback reports when width is left unconstrained, or for a container its
// max-content width.
float measureGridItemMinWidth(
    yoga::Node* item,
    Direction direction,
    float ownerWidth,
    float ownerHeight,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount) {
  const auto& style = item->style();
  float minimum = 0.0f;
  const auto minWidth = style.minDimension(Dimension::Width);
  if (minWidth.isPoints()) {
    minimum = std::max(minimum, minWidth.value().unwrap());
  }
  const auto width = style.dimension(Dimension::Width);
  if (width.isPoints()) {
    minimum = std::max(minimum, width.value().unwrap());
  }
  if (item->hasMeasureFunc() || item->getChildCount() > 0) {
    calculateLayoutInternal(
        item,
        YGUndefined,
        YGUndefined,
        direction,
        SizingMode::MaxContent,
        SizingMode::MaxContent,
        ownerWidth,
        ownerHeight,
        /*performLayout=*/false,
        LayoutPassReason::kMeasureChild,
        layoutMarkerData,
        depth,
        generationCount);
    minimum =
        std::max(minimum, item->getLayout().measuredDimension(Dimension::Width));
  }
  return minimum;
}

// Adds the per-column content minimums of a grid's items into `minimums`,
// indexed by local column. Subgrid children forward the minimums of their own
// items onto the parent columns they span, one local column at a time; other
// items contribute only to a single spanned column.
void computeColumnContentMinimums(
    yoga::Node* grid,
    size_t localColumnCount,
    std::vector<float>& minimums,
    Direction direction,
    float ownerWidth,
    float ownerHeight,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount) {
  for (auto item : grid->getLayoutChildren()) {
    const auto& style = item->style();
    if (style.display() == Display::None ||
        style.positionType() == PositionType::Absolute) {
      continue;
    }
    const TrackRange columns = resolveTrackRange(
        style.gridColumnStart(), style.gridColumnEnd(), localColumnCount);
    if (isColumnSubgrid(item)) {
      // The subgrid shares the spanned parent columns, so its items' minimums
      // land on the shared parent columns through as many levels of subgrid
      // as are chained together.
      item->cloneChildrenIfNeeded();
      std::vector<float> nested(columns.span(), 0.0f);
      computeColumnContentMinimums(
          item,
          columns.span(),
          nested,
          direction,
          ownerWidth,
          ownerHeight,
          layoutMarkerData,
          depth,
          generationCount);
      for (size_t i = 0; i < columns.span(); i++) {
        minimums[columns.start + i] =
            std::max(minimums[columns.start + i], nested[i]);
      }
    } else if (columns.span() == 1) {
      minimums[columns.start] = std::max(
          minimums[columns.start],
          measureGridItemMinWidth(
              item,
              direction,
              ownerWidth,
              ownerHeight,
              layoutMarkerData,
              depth,
              generationCount));
    }
    // An item spanning multiple columns without a column subgrid does not
    // distribute its intrinsic width over the spanned tracks.
  }
}

// Distributes the space left behind by inflexible tracks to the fr tracks,
// never below a track's floor. When the floors together exceed the remaining
// space, every fr track keeps its floor and the grid overflows; no track ever
// gets a negative size.
void resolveFrTracks(
    std::vector<float>& sizes,
    const std::vector<float>& floors,
    const std::vector<float>& frFactors,
    float remaining) {
  const size_t count = sizes.size();
  if (yoga::isUndefined(remaining)) {
    // Under an indefinite available space an fr track sizes to its floor.
    for (size_t i = 0; i < count; i++) {
      if (frFactors[i] > 0.0f) {
        sizes[i] = floors[i];
      }
    }
    return;
  }

  std::vector<bool> frozen(count, false);
  float totalFr = 0.0f;
  for (size_t i = 0; i < count; i++) {
    totalFr += frFactors[i];
  }
  while (totalFr > 0.0f) {
    const float share = remaining / totalFr;
    size_t freeze = count;
    for (size_t i = 0; i < count; i++) {
      if (!frozen[i] && frFactors[i] > 0.0f &&
          share * frFactors[i] < floors[i]) {
        freeze = i;
        break;
      }
    }
    if (freeze == count) {
      for (size_t i = 0; i < count; i++) {
        if (!frozen[i] && frFactors[i] > 0.0f) {
          sizes[i] = share * frFactors[i];
        }
      }
      break;
    }
    frozen[freeze] = true;
    sizes[freeze] = floors[freeze];
    remaining -= floors[freeze];
    totalFr -= frFactors[freeze];
  }
}

// Resolves the container's own column tracks against its definite inner
// width: points tracks keep their declared size, fr tracks share the leftover
// space floored by their minmax lower bound and the content minimums of the
// items landing in them.
TrackAxis resolveColumnTracks(
    const GridTrackList& tracks,
    const std::vector<float>& contentMinimums,
    float availableInnerWidth,
    float columnGap) {
  const size_t count = tracks.size();
  TrackAxis axis;
  axis.sizes.assign(count, 0.0f);
  std::vector<float> floors(count, 0.0f);
  std::vector<float> frFactors(count, 0.0f);

  float inflexibleTotal = 0.0f;
  for (size_t i = 0; i < count; i++) {
    const auto& track = tracks[i];
    const float declaredFloor =
        resolveSizingLength(track.minSizingFunction, availableInnerWidth);
    if (track.maxSizingFunction.isStretch() &&
        track.maxSizingFunction.value().unwrap() > 0.0f) {
      floors[i] = std::max(declaredFloor, contentMinimums[i]);
      frFactors[i] = track.maxSizingFunction.value().unwrap();
    } else if (
        track.minSizingFunction.isPoints() &&
        track.maxSizingFunction.isPoints()) {
      // A fixed track keeps its declared size regardless of content.
      axis.sizes[i] = declaredFloor;
      inflexibleTotal += axis.sizes[i];
    } else {
      // An auto track sizes to its content, above any declared floor.
      axis.sizes[i] = std::max(declaredFloor, contentMinimums[i]);
      inflexibleTotal += axis.sizes[i];
    }
  }

  const float gaps = columnGap * static_cast<float>(count - 1);
  const float remaining = yoga::isUndefined(availableInnerWidth)
      ? YGUndefined
      : availableInnerWidth - gaps - inflexibleTotal;
  resolveFrTracks(axis.sizes, floors, frFactors, remaining);

  axis.offsets = lineOffsets(axis.sizes, columnGap);
  return axis;
}

struct ItemPlacement {
  yoga::Node* item;
  TrackRange columns;
  TrackRange rows;
};

} // namespace

void calculateGridLayout(
    yoga::Node* const node,
    const float availableWidth,
    const float availableHeight,
    const Direction direction,
    const SizingMode widthSizingMode,
    const SizingMode heightSizingMode,
    const float ownerWidth,
    const float ownerHeight,
    const float availableInnerWidth,
    const float availableInnerHeight,
    const bool performLayout,
    LayoutData& layoutMarkerData,
    const uint32_t depth,
    const uint32_t generationCount) {
  const auto& style = node->style();
  const float marginAxisRow =
      style.computeMarginForAxis(FlexDirection::Row, ownerWidth);
  const float marginAxisColumn =
      style.computeMarginForAxis(FlexDirection::Column, ownerWidth);
  const float paddingAndBorderRow =
      paddingAndBorderForAxis(node, FlexDirection::Row, direction, ownerWidth);
  const float paddingAndBorderColumn = paddingAndBorderForAxis(
      node, FlexDirection::Column, direction, ownerWidth);

  const float columnGap =
      style.computeGapForDimension(Dimension::Width, availableInnerWidth);
  const float rowGap =
      style.computeGapForDimension(Dimension::Height, availableInnerHeight);

  // STEP 1: RESOLVE COLUMN TRACKS. A column subgrid shares the tracks its
  // parent grid resolved for it in this layout generation; any other grid
  // resolves its own template columns.
  TrackAxis columns;
  float columnGapUsed = columnGap;
  const auto& inherited = node->getLayout().inheritedGridColumns;
  const bool useInheritedColumns = isColumnSubgrid(node) &&
      inherited.generation == generationCount && !inherited.sizes.empty();
  if (useInheritedColumns) {
    columns.sizes = inherited.sizes;
    columnGapUsed = inherited.gap;
    columns.offsets = lineOffsets(columns.sizes, columnGapUsed);
  } else {
    GridTrackList fallbackTracks;
    const GridTrackList* templateColumns = &style.gridTemplateColumns();
    if (templateColumns->empty()) {
      fallbackTracks.push_back(GridTrackSize::fr(1.0f));
      templateColumns = &fallbackTracks;
    }
    std::vector<float> contentMinimums(templateColumns->size(), 0.0f);
    computeColumnContentMinimums(
        node,
        templateColumns->size(),
        contentMinimums,
        direction,
        availableInnerWidth,
        availableInnerHeight,
        layoutMarkerData,
        depth,
        generationCount);
    columns = resolveColumnTracks(
        *templateColumns, contentMinimums, availableInnerWidth, columnGap);
  }
  const size_t columnCount = columns.sizes.size();

  // STEP 2: RESOLVE ROW TRACKS. Rows are points-sized; an undeclared row
  // sizes to its content.
  const GridTrackList& templateRows = style.gridTemplateRows();
  const size_t rowCount = std::max<size_t>(templateRows.size(), 1);
  std::vector<float> rowSizes(rowCount, 0.0f);
  std::vector<bool> rowIsAuto(rowCount, false);
  if (templateRows.empty()) {
    rowIsAuto[0] = true;
  } else {
    for (size_t i = 0; i < rowCount; i++) {
      const auto& track = templateRows[i];
      if (track.minSizingFunction.isPoints() &&
          track.maxSizingFunction.isPoints()) {
        rowSizes[i] =
            resolveSizingLength(track.maxSizingFunction, availableInnerHeight);
      } else {
        rowIsAuto[i] = true;
      }
    }
  }

  // STEP 3: PLACE ITEMS. Zero out display: none subtrees, skip absolute
  // children (handled at the end), and hand each column subgrid the tracks it
  // shares, dirtying it when they changed so it cannot reuse a stale layout.
  std::vector<ItemPlacement> placements;
  for (auto child : node->getLayoutChildren()) {
    child->processDimensions();
    const auto& childStyle = child->style();
    if (childStyle.display() == Display::None) {
      if (performLayout) {
        zeroOutLayoutRecursively(child);
        child->setHasNewLayout(true);
        child->setDirty(false);
      }
      continue;
    }
    if (childStyle.positionType() == PositionType::Absolute) {
      continue;
    }
    ItemPlacement placement{
        child,
        resolveTrackRange(
            childStyle.gridColumnStart(),
            childStyle.gridColumnEnd(),
            columnCount),
        resolveTrackRange(
            childStyle.gridRowStart(), childStyle.gridRowEnd(), rowCount)};
    if (isColumnSubgrid(child)) {
      InheritedGridColumns shared;
      shared.sizes.assign(
          columns.sizes.begin() + placement.columns.start,
          columns.sizes.begin() + placement.columns.end);
      shared.gap = columnGapUsed;
      auto& childShared = child->getLayout().inheritedGridColumns;
      if (!(childShared == shared)) {
        childShared.sizes = shared.sizes;
        childShared.gap = shared.gap;
        child->setDirty(true);
      }
      childShared.generation = generationCount;
    }
    placements.push_back(placement);
  }

  // STEP 4: SIZE AUTO ROWS to the tallest content height of the items placed
  // singly in them, measured at their column width.
  for (const auto& placement : placements) {
    if (placement.rows.span() != 1 || !rowIsAuto[placement.rows.start]) {
      continue;
    }
    yoga::Node* item = placement.item;
    float contentHeight = 0.0f;
    if (item->hasDefiniteLength(Dimension::Height, availableInnerHeight)) {
      contentHeight = item
                          ->getResolvedDimension(
                              direction,
                              Dimension::Height,
                              availableInnerHeight,
                              availableInnerWidth)
                          .unwrap();
    } else {
      const float areaWidth = columns.offsets[placement.columns.end] -
          columns.offsets[placement.columns.start] - columnGapUsed;
      float itemWidth = areaWidth;
      if (item->hasDefiniteLength(Dimension::Width, availableInnerWidth)) {
        itemWidth = item
                        ->getResolvedDimension(
                            direction,
                            Dimension::Width,
                            availableInnerWidth,
                            availableInnerWidth)
                        .unwrap();
      }
      calculateLayoutInternal(
          item,
          itemWidth,
          YGUndefined,
          direction,
          SizingMode::StretchFit,
          SizingMode::MaxContent,
          availableInnerWidth,
          availableInnerHeight,
          /*performLayout=*/false,
          LayoutPassReason::kMeasureChild,
          layoutMarkerData,
          depth,
          generationCount);
      contentHeight = item->getLayout().measuredDimension(Dimension::Height);
    }
    rowSizes[placement.rows.start] =
        std::max(rowSizes[placement.rows.start], contentHeight);
  }
  const std::vector<float> rowOffsets = lineOffsets(rowSizes, rowGap);

  // STEP 5: LAY OUT ITEMS in their grid areas. An item stretches to its area
  // on each axis unless it states a definite size there.
  const float contentOriginX = node->getLayout().border(PhysicalEdge::Left) +
      node->getLayout().padding(PhysicalEdge::Left);
  const float contentOriginY = node->getLayout().border(PhysicalEdge::Top) +
      node->getLayout().padding(PhysicalEdge::Top);
  for (const auto& placement : placements) {
    yoga::Node* item = placement.item;
    const float areaX = columns.offsets[placement.columns.start];
    const float areaWidth = columns.offsets[placement.columns.end] -
        columns.offsets[placement.columns.start] - columnGapUsed;
    const float areaY = rowOffsets[placement.rows.start];
    const float areaHeight = rowOffsets[placement.rows.end] -
        rowOffsets[placement.rows.start] - rowGap;

    float itemWidth = areaWidth;
    if (item->hasDefiniteLength(Dimension::Width, availableInnerWidth)) {
      itemWidth = item
                      ->getResolvedDimension(
                          direction,
                          Dimension::Width,
                          availableInnerWidth,
                          availableInnerWidth)
                      .unwrap();
    }
    float itemHeight = areaHeight;
    if (item->hasDefiniteLength(Dimension::Height, availableInnerHeight)) {
      itemHeight = item
                       ->getResolvedDimension(
                           direction,
                           Dimension::Height,
                           availableInnerHeight,
                           availableInnerWidth)
                       .unwrap();
    }

    calculateLayoutInternal(
        item,
        itemWidth,
        itemHeight,
        direction,
        SizingMode::StretchFit,
        SizingMode::StretchFit,
        availableInnerWidth,
        availableInnerHeight,
        performLayout,
        LayoutPassReason::kGridLayout,
        layoutMarkerData,
        depth,
        generationCount);
    node->setLayoutHadOverflow(
        node->getLayout().hadOverflow() || item->getLayout().hadOverflow());

    if (performLayout) {
      const Direction childDirection = item->resolveDirection(direction);
      item->setPosition(childDirection, availableInnerWidth, availableInnerHeight);
      item->setLayoutPosition(
          item->getLayout().position(PhysicalEdge::Left) + contentOriginX +
              areaX,
          PhysicalEdge::Left);
      item->setLayoutPosition(
          item->getLayout().position(PhysicalEdge::Top) + contentOriginY +
              areaY,
          PhysicalEdge::Top);
    }
  }

  // STEP 6: FINAL DIMENSIONS. Under a definite available size the container
  // takes it; sized by content it wraps its tracks.
  const float tracksWidth = columns.offsets.back() - columnGapUsed;
  const float tracksHeight = rowOffsets.back() - rowGap;

  node->setLayoutMeasuredDimension(
      boundAxis(
          node,
          FlexDirection::Row,
          direction,
          availableWidth - marginAxisRow,
          ownerWidth,
          ownerWidth),
      Dimension::Width);
  node->setLayoutMeasuredDimension(
      boundAxis(
          node,
          FlexDirection::Column,
          direction,
          availableHeight - marginAxisColumn,
          ownerHeight,
          ownerWidth),
      Dimension::Height);

  if (widthSizingMode == SizingMode::MaxContent ||
      (widthSizingMode == SizingMode::FitContent &&
       style.overflow() != Overflow::Scroll)) {
    node->setLayoutMeasuredDimension(
        boundAxis(
            node,
            FlexDirection::Row,
            direction,
            tracksWidth + paddingAndBorderRow,
            ownerWidth,
            ownerWidth),
        Dimension::Width);
  } else if (widthSizingMode == SizingMode::FitContent) {
    node->setLayoutMeasuredDimension(
        yoga::maxOrDefined(
            yoga::minOrDefined(
                availableInnerWidth + paddingAndBorderRow,
                boundAxisWithinMinAndMax(
                    node,
                    direction,
                    FlexDirection::Row,
                    FloatOptional{tracksWidth + paddingAndBorderRow},
                    ownerWidth,
                    ownerWidth)
                    .unwrap()),
            paddingAndBorderRow),
        Dimension::Width);
  }

  if (heightSizingMode == SizingMode::MaxContent ||
      (heightSizingMode == SizingMode::FitContent &&
       style.overflow() != Overflow::Scroll)) {
    node->setLayoutMeasuredDimension(
        boundAxis(
            node,
            FlexDirection::Column,
            direction,
            tracksHeight + paddingAndBorderColumn,
            ownerHeight,
            ownerWidth),
        Dimension::Height);
  } else if (heightSizingMode == SizingMode::FitContent) {
    node->setLayoutMeasuredDimension(
        yoga::maxOrDefined(
            yoga::minOrDefined(
                availableInnerHeight + paddingAndBorderColumn,
                boundAxisWithinMinAndMax(
                    node,
                    direction,
                    FlexDirection::Column,
                    FloatOptional{tracksHeight + paddingAndBorderColumn},
                    ownerHeight,
                    ownerWidth)
                    .unwrap()),
            paddingAndBorderColumn),
        Dimension::Height);
  }

  if (yoga::isDefined(availableInnerWidth) &&
      tracksWidth > availableInnerWidth &&
      !yoga::inexactEquals(tracksWidth, availableInnerWidth)) {
    node->setLayoutHadOverflow(true);
  }

  // STEP 7: SIZING AND POSITIONING ABSOLUTE CHILDREN, as for flex containers.
  if (performLayout &&
      (style.positionType() != PositionType::Static ||
       node->alwaysFormsContainingBlock() || depth == 1)) {
    layoutAbsoluteDescendants(
        node,
        node,
        widthSizingMode,
        direction,
        layoutMarkerData,
        depth,
        generationCount,
        0.0f,
        0.0f,
        availableInnerWidth,
        availableInnerHeight);
  }
}

} // namespace facebook::yoga
