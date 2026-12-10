#pragma once

#include <mapbox/geojsonvt/clip.hpp>
#include <mapbox/geojsonvt/types.hpp>

#include <iterator>
#include <memory>

namespace mapbox {
namespace geojsonvt {
namespace detail {

inline void shiftCoords(vt_features& features, double offset) {
    for (auto& feature : features) {
        // Shared source geometries are immutable: copy before shifting so other
        // features sharing the same geometry are unaffected.
        auto shifted = std::make_shared<vt_geometry>(*feature.geometry);
        mapbox::geometry::for_each_point(*shifted,
                                          [offset](vt_point& point) { point.x += offset; });
        feature.geometry = std::move(shifted);
        feature.bbox.min.x += offset;
        feature.bbox.max.x += offset;
    }
}

inline vt_features wrap(const vt_features& features, double buffer, const bool lineMetrics) {
    // left world copy
    auto left = clip<0>(features, -1 - buffer, buffer, -1, 2, lineMetrics);
    // right world copy
    auto right = clip<0>(features, 1 - buffer, 2 + buffer, -1, 2, lineMetrics);

    if (left.empty() && right.empty())
        return features;

    // center world copy
    auto merged = clip<0>(features, -buffer, 1 + buffer, -1, 2, lineMetrics);

    if (!left.empty()) {
        // merge left into center
        shiftCoords(left, 1.0);
        merged.insert(merged.begin(), std::make_move_iterator(left.begin()),
                      std::make_move_iterator(left.end()));
    }
    if (!right.empty()) {
        // merge right into center
        shiftCoords(right, -1.0);
        merged.insert(merged.end(), std::make_move_iterator(right.begin()),
                      std::make_move_iterator(right.end()));
    }
    return merged;
}

} // namespace detail
} // namespace geojsonvt
} // namespace mapbox
