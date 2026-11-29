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

#include "decoder/writing_layout.hpp"

namespace aribcaption::writing_layout {

bool WritingPosition::ReachesRightEdge(int left) const {
    return left >= geometry_.display_origin_x + geometry_.display_area_width;
}

bool WritingPosition::ReachesBottomEdge(int top) const {
    return top > geometry_.display_origin_y + geometry_.display_area_height;
}

void WritingPosition::GoHome(bool positioned) {
    inited_ = positioned;
    pending_wrap_ = false;
    if (geometry_.mode == WritingMode::kVertical) {
        // APS(0, 0): top-right cell of the display area.
        left_ = geometry_.display_origin_x + geometry_.display_area_width - geometry_.section_width;
        top_ = geometry_.display_origin_y;
    } else {
        // Historical horizontal default: top-left corner at the origin.
        left_ = geometry_.display_origin_x;
        top_ = geometry_.display_origin_y;
    }
}

void WritingPosition::Reset(const WritingGeometry& geometry) {
    geometry_ = geometry;
    GoHome(false);
}

void WritingPosition::ApplyFormat(const WritingGeometry& geometry) {
    WritingMode old_mode = geometry_.mode;
    bool was_inited = inited_;

    geometry_ = geometry;

    if (old_mode != geometry_.mode) {
        // Direction switch: new format starts at its home APS(0, 0), old pending
        // wrap is dropped, already emitted characters and regions stay as they are.
        // An unpositioned decoder state stays unpositioned, so its next character
        // still goes through the historical SDP initialisation.
        GoHome(was_inited);
    }

    // A size / spacing / display-area change with the same direction keeps the
    // current top-left corner exactly, and a pending wrap stays pending once.
}

CellRect WritingPosition::NextCellRect() const {
    return CellRect{left_, top_, geometry_.section_width, geometry_.section_height};
}

void WritingPosition::SetAbsoluteCell(int aps_row, int aps_column) {
    pending_wrap_ = false;
    inited_ = true;

    if (geometry_.mode == WritingMode::kVertical) {
        // APS(row, column): row = right-to-left column number, column = row in it.
        left_ = geometry_.display_origin_x + geometry_.display_area_width -
                (aps_row + 1) * geometry_.section_width;
        top_ = geometry_.display_origin_y + aps_column * geometry_.section_height;
    } else {
        left_ = geometry_.display_origin_x + aps_column * geometry_.section_width;
        top_ = geometry_.display_origin_y + aps_row * geometry_.section_height;
    }
}

void WritingPosition::SetAbsoluteCoordinate(int x, int y) {
    pending_wrap_ = false;
    inited_ = true;
    left_ = x;
    top_ = y - geometry_.section_height;
}

void WritingPosition::MoveRelative(int cells_forward, int cells_column) {
    if (!inited_ || left_ < 0 || top_ < 0) {
        GoHome(true);
    }

    ApplyPendingWrap();

    if (geometry_.mode == WritingMode::kVertical) {
        // Forward = down, column move: positive = one column left.
        int forward = cells_forward;
        int side = cells_column;

        while (side > 0) {  // left
            left_ -= geometry_.section_width;
            side--;
            if (left_ < geometry_.display_origin_x) {
                left_ = geometry_.display_origin_x + geometry_.display_area_width - geometry_.section_width;
            }
        }
        while (side < 0) {  // right
            left_ += geometry_.section_width;
            side++;
            if (left_ >= geometry_.display_origin_x + geometry_.display_area_width) {
                left_ = geometry_.display_origin_x;
            }
        }
        while (forward < 0) {  // up
            top_ -= geometry_.section_height;
            forward++;
            if (top_ < geometry_.display_origin_y) {
                top_ = geometry_.display_origin_y + geometry_.display_area_height;
            }
        }
        while (forward > 0) {  // down
            top_ += geometry_.section_height;
            forward--;
            if (ReachesBottomEdge(top_)) {
                if (forward == 0) {
                    // Reached the bottom of the column: defer the wrap to the next
                    // character or relative move.
                    pending_wrap_ = true;
                    top_ -= geometry_.section_height;
                    break;
                }
                top_ = geometry_.display_origin_y;
                left_ -= geometry_.section_width;
                if (left_ < geometry_.display_origin_x) {
                    left_ = geometry_.display_origin_x + geometry_.display_area_width - geometry_.section_width;
                }
            }
        }
    } else {
        // Historical horizontal movement.
        int forward = cells_forward;
        int side = cells_column;

        while (forward < 0) {  // left
            left_ -= geometry_.section_width;
            forward++;
            if (left_ < geometry_.display_origin_x) {
                left_ = geometry_.display_origin_x + geometry_.display_area_width - geometry_.section_width;
                top_ -= geometry_.section_height;
            }
        }
        while (forward > 0) {  // right
            left_ += geometry_.section_width;
            forward--;
            if (ReachesRightEdge(left_)) {
                if (forward == 0) {
                    pending_wrap_ = true;
                    break;
                }
                left_ = geometry_.display_origin_x;
                top_ += geometry_.section_height;
            }
        }
        while (side < 0) {  // up
            top_ -= geometry_.section_height;
            side++;
            if (top_ < geometry_.display_origin_y) {
                top_ = geometry_.display_origin_y + geometry_.display_area_height;
            }
        }
        while (side > 0) {  // down
            top_ += geometry_.section_height;
            side--;
            if (ReachesBottomEdge(top_)) {
                top_ = geometry_.display_origin_y + geometry_.section_height;
            }
        }
    }
}

void WritingPosition::MoveToNewline() {
    if (!inited_ || left_ < 0 || top_ < 0) {
        GoHome(true);
    }

    // APR consumes the pending wrap, so a full line followed by APR moves only once.
    pending_wrap_ = false;

    if (geometry_.mode == WritingMode::kVertical) {
        // Back to the top of the next column to the left.
        top_ = geometry_.display_origin_y;
        left_ -= geometry_.section_width;
        if (left_ < geometry_.display_origin_x) {
            left_ = geometry_.display_origin_x + geometry_.display_area_width - geometry_.section_width;
        }
    } else {
        // Historical behaviour: to the first position of the line, then down once.
        left_ = geometry_.display_origin_x;
        top_ += geometry_.section_height;
        if (ReachesBottomEdge(top_)) {
            top_ = geometry_.display_origin_y + geometry_.section_height;
        }
    }
}

void WritingPosition::ApplyPendingWrap() {
    if (!pending_wrap_) {
        return;
    }
    pending_wrap_ = false;

    if (geometry_.mode == WritingMode::kVertical) {
        top_ = geometry_.display_origin_y;
        left_ -= geometry_.section_width;
        if (left_ < geometry_.display_origin_x) {
            left_ = geometry_.display_origin_x + geometry_.display_area_width - geometry_.section_width;
        }
    } else {
        left_ = geometry_.display_origin_x;
        top_ += geometry_.section_height;
        if (ReachesBottomEdge(top_)) {
            top_ = geometry_.display_origin_y + geometry_.section_height;
        }
    }
}

bool NeedsNewRegion(const CaptionChar& previous,
                    const CaptionChar& current,
                    const CellRect& current_rect) {
    if (previous.writing_mode != current.writing_mode) {
        return true;
    }
    if (previous.section_width() != current.section_width() ||
        previous.section_height() != current.section_height()) {
        return true;
    }
    if (current.writing_mode == WritingMode::kVertical) {
        // The next cell below the previous one in the same column.
        return !(current_rect.left == previous.x &&
                 current_rect.top == previous.y + previous.section_height());
    }
    // The cell immediately right of the previous one on the same line.
    return !(current_rect.left == previous.x + previous.section_width() &&
             current_rect.top == previous.y);
}

}  // namespace aribcaption::writing_layout
