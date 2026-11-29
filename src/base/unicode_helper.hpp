/*
 * Copyright (C) 2023 magicxqq <xqq@xqq.im>. All rights reserved.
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

#ifndef ARIBCAPTION_UNICODE_HELPER_HPP
#define ARIBCAPTION_UNICODE_HELPER_HPP

#include <cstdint>

namespace unicode {

inline bool IsSpaceCharacter(uint32_t codepoint) {
    if (codepoint == 0x0009 || codepoint == 0x0020 ||
        codepoint == 0x00A0 || codepoint == 0x1680 ||
        codepoint == 0x3000 || codepoint == 0x202F ||
        codepoint == 0x205F || (codepoint >= 0x2000 && codepoint <= 0x200A)) {
        return true;
    }
    return false;
}

inline bool IsHalfwidthCharacter(uint32_t codepoint) {
    if ((codepoint != 0 && (codepoint & 0xFFFFFF00) == 0) ||
        (codepoint >= 0xFF61 && codepoint <= 0xFF9F) ||
        (codepoint >= 0xFFE8 && codepoint <= 0xFFEE)) {
        return true;
    }
    return false;
}

inline bool IsPrivateUseArea(uint32_t codepoint) {
    return (codepoint >= 0xE000 && codepoint <= 0xF8FF) ||
           (codepoint >= 0xF0000 && codepoint <= 0xFFFFD) ||
           (codepoint >= 0x100000 && codepoint <= 0x10FFFD);
}

/**
 * True for characters that have a vertical writing alternate in the fixed CJK font
 * (OpenType 'vert' / 'vrt2' features). These are the Japanese punctuation glyphs the
 * contract explicitly routes through vertical forms; other CJK ideographs and kana
 * keep their default glyph drawn upright.
 */
inline bool HasVerticalAlternate(uint32_t codepoint) {
    switch (codepoint) {
        case 0x3001:  // 、 ideographic comma
        case 0x3002:  // 。 ideographic full stop
        case 0x3008:  // 〈
        case 0x3009:  // 〉
        case 0x300A:  // 《
        case 0x300B:  // 》
        case 0x300C:  // 「
        case 0x300D:  // 」
        case 0x300E:  // 『
        case 0x300F:  // 』
        case 0x3010:  // 【
        case 0x3011:  // 】
        case 0x3014:  // 〔
        case 0x3015:  // 〕
        case 0x3016:  // 〖
        case 0x3017:  // 〗
        case 0x3018:  // 〘
        case 0x3019:  // 〙
        case 0x301A:  // 〚
        case 0x301B:  // 〛
        case 0x301C:  // 〜
        case 0x301D:  // 〝
        case 0x301E:  // 〞
        case 0x3021:  // 〡
        case 0x3022:  // 〢
        case 0x3023:  // 〣
        case 0x3024:  // 〤
        case 0x3025:  // 〥
        case 0x3026:  // 〦
        case 0x3027:  // 〧
        case 0x3028:  // 〨
        case 0x3029:  // 〩
        case 0x30FB:  // ・ katakana middle dot
        case 0xFF5E:  // ～ fullwidth tilde
        case 0xFF08:  // （
        case 0xFF09:  // ）
        case 0xFF3B:  // ［
        case 0xFF3D:  // ］
        case 0xFF5B:  // ｛
        case 0xFF5D:  // ｝
            return true;
        default:
            return false;
    }
}

}  // namespace unicode

#endif  // ARIBCAPTION_UNICODE_HELPER_HPP
