/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <yoga/algorithm/SizingMode.h>
#include <yoga/enums/Direction.h>
#include <yoga/event/event.h>

namespace facebook::yoga {

class Node;

// Lays out the children of a grid container (Display::Grid) on its resolved
// column and row tracks instead of flex lines. Supports explicit, 1-based
// placement of items into a finite set of declared tracks: column tracks
// sized in points, fr, or points-to-fr minmax, row tracks sized in points.
// A child with gridSubgridColumns() shares the column tracks it spans from
// this container rather than resolving its own.
//
// Mirrors the tail of the flex algorithm: computes the container's measured
// dimensions, positions in-flow children when `performLayout` is set, zeroes
// out display: none children, and lays out absolute descendants.
void calculateGridLayout(
    yoga::Node* node,
    float availableWidth,
    float availableHeight,
    Direction direction,
    SizingMode widthSizingMode,
    SizingMode heightSizingMode,
    float ownerWidth,
    float ownerHeight,
    float availableInnerWidth,
    float availableInnerHeight,
    bool performLayout,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount);

} // namespace facebook::yoga
