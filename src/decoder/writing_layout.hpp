/*
 * Copyright (C) 2026 magicxqq <xqq@xqq.im>. All rights reserved.
 *
 * This file is part of libaribcaption.
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#ifndef ARIBCAPTION_WRITING_LAYOUT_HPP
#define ARIBCAPTION_WRITING_LAYOUT_HPP

#include <cstdint>
#include "aribcaption/caption.hpp"

namespace aribcaption::writing_layout {

/**
 * Writing format derived from the SWF (Set Writing Format) code.
 *
 * ARIB STD-B24 only defines vertical writing for SWF 8 and 10; every other SWF
 * keeps the historical horizontal flow.
 */
inline constexpr bool IsVerticalWritingFormat(int swf) {
    return swf == 8 || swf == 10;
}
/**
 * Converts a SWF code into the caption writing direction.
 */
inline constexpr WritingMode WritingModeForFormat(int swf) {
    return IsVerticalWritingFormat(swf) ? WritingMode::kVertical : WritingMode::kHorizontal;
}

/**
 * Everything the position state needs to know about the current writing format.
 *
 * All values are screen dots. section_width / section_height are the size of one
 * character cell exactly as CaptionChar::section_width() / section_height()
 * compute it; they are never swapped to fake a vertical layout.
 */
struct WritingGeometry {
    WritingMode mode = WritingMode::kHorizontal;

    int display_origin_x = 0;          ///< display area origin x (SDP)
    int display_origin_y = 0;          ///< display area origin y (SDP)
    int display_area_width = 960;      ///< display area width (SDF)
    int display_area_height = 540;     ///< display area height (SDF)
    int section_width = 40;            ///< current character cell width
    int section_height = 60;           ///< current character cell height

    friend bool operator==(const WritingGeometry& lhs, const WritingGeometry& rhs) {
        return lhs.mode == rhs.mode &&
               lhs.display_origin_x == rhs.display_origin_x &&
               lhs.display_origin_y == rhs.display_origin_y &&
               lhs.display_area_width == rhs.display_area_width &&
               lhs.display_area_height == rhs.display_area_height &&
               lhs.section_width == rhs.section_width &&
               lhs.section_height == rhs.section_height;
    }
    friend bool operator!=(const WritingGeometry& lhs, const WritingGeometry& rhs) {
        return !(lhs == rhs);
    }
};

/**
 * Screen rectangle of a character cell, in dots.
 */
struct CellRect {
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;

    friend bool operator==(const CellRect& lhs, const CellRect& rhs) {
        return lhs.left == rhs.left && lhs.top == rhs.top &&
               lhs.width == rhs.width && lhs.height == rhs.height;
    }
    friend bool operator!=(const CellRect& lhs, const CellRect& rhs) {
        return !(lhs == rhs);
    }
};

/**
 * The single source of truth for where the next character cell is placed.
 *
 * The decoder's control-sequence handling and the renderer share this state:
 * APS / ACPS / APF / APB / APD / APU / PAPF / APR, every size or spacing change,
 * and the deferred column wrap all live here. Nothing is derived by swapping the
 * x / y of an emitted character.
 *
 * The position is kept as real screen dots of the next cell's top-left corner.
 * In the vertical flow it is a true transpose of the historical horizontal flow:
 *   - the cell immediately below, at the bottom edge the next column to the left
 *     (wrap deferred until the next visible character or relative move);
 *   - APR returns to the top of the next column to the left and consumes a pending
 *     wrap, so a full column followed by APR moves left only once;
 *   - APF / PAPF move down, APB up, APD one column left, APU one column right,
 *     keeping the row inside the column;
 *   - APS(row, column) reads row as the right-to-left column number and column as
 *     the top-to-bottom cell number: left = origin_x + area_width -
 *     (row + 1) * section_width, top = origin_y + column * section_height.
 *     The unpositioned default is APS(0, 0), i.e. the top-right cell.
 *
 * Horizontal flow keeps the historical semantics unchanged, including the
 * unpositioned default top-left corner of (0, -section_height) and the wrap
 * conditions on the exact dot coordinates.
 */
class WritingPosition {
public:
    WritingPosition() = default;

    /**
     * Restores the format defaults: an unpositioned state at the home of the
     * current direction.
     */
    void Reset(const WritingGeometry& geometry);

    /**
     * Applies the current format.
     *
     * A direction change drops the old pending wrap and returns to the new format's
     * home APS(0, 0); already emitted characters and regions are untouched. Size /
     * spacing / display-area changes with the same direction keep the already
     * placed top-left corner (or the current default) and let the next character
     * continue with the new cell size. A pending wrap stays registered exactly once.
     */
    void ApplyFormat(const WritingGeometry& geometry);

    [[nodiscard]] bool has_pending_wrap() const { return pending_wrap_; }
    [[nodiscard]] bool is_unpositioned() const { return !inited_; }
    [[nodiscard]] WritingMode mode() const { return geometry_.mode; }
    [[nodiscard]] const WritingGeometry& geometry() const { return geometry_; }

    /**
     * Screen rectangle of the next character cell, top-left plus current size.
     */
    [[nodiscard]] CellRect NextCellRect() const;

    /**
     * Screen top-left corner of the next character cell (CaptionChar::x / y).
     */
    [[nodiscard]] int NextLeft() const { return left_; }
    [[nodiscard]] int NextTop() const { return top_; }

    /**
     * APS(row, column). In horizontal mode row is the cell row and column the cell
     * column. In vertical mode row is the right-to-left column number and column is
     * the top-to-bottom cell number inside that column.
     */
    void SetAbsoluteCell(int aps_row, int aps_column);

    /**
     * ACPS(x, y): x is the cell left edge, y is the cell bottom edge, in screen
     * dots, not translated by the display origin. Cancels a pending wrap.
     */
    void SetAbsoluteCoordinate(int x, int y);

    /**
     * Moves the active position by cell steps.
     *
     * cells_forward is along the flow: right in horizontal, down in vertical.
     * cells_column is across the flow: down in horizontal, one column left in
     * vertical. Consumes a pending wrap, then wraps around at the display edges
     * symmetrically to the horizontal flow.
     */
    void MoveRelative(int cells_forward, int cells_column);

    /**
     * APR: start of the next line (horizontal) / next column to the left (vertical).
     * Consumes a pending wrap so a full line followed by APR moves only once.
     */
    void MoveToNewline();

    /**
     * Consumes a registered pending wrap. A pending wrap is consumed by the next
     * visible character or relative movement, but not by an explicit APS / ACPS.
     */
    void ApplyPendingWrap();

private:
    void GoHome(bool positioned);
    [[nodiscard]] bool ReachesRightEdge(int left) const;
    [[nodiscard]] bool ReachesBottomEdge(int top) const;

private:
    WritingGeometry geometry_;
    int left_ = 0;
    int top_ = 0;
    bool inited_ = false;
    bool pending_wrap_ = false;
};

/**
 * True when the current character starts a new region relative to the previous one.
 *
 * A new region is needed when the direction differs, when the section size differs,
 * or when the cell is not the direct continuation of the previous cell along the
 * flow (next cell right in horizontal, next cell down in vertical). Region
 * rectangles are the union of the actual character cells.
 */
bool NeedsNewRegion(const CaptionChar& previous,
                    const CaptionChar& current,
                    const CellRect& current_rect);

}  // namespace aribcaption::writing_layout

#endif  // ARIBCAPTION_WRITING_LAYOUT_HPP
