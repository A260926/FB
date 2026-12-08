package lz4block

//go:generate go run -C _gen . -arch amd64 -out ../decode_amd64.s
//go:generate go run -C _gen . -arch arm64 -out ../decode_arm64.s

import (
	"encoding/binary"
)

// decodeBlockGo is the portable decoder. It backs decodeBlock where there
// is no assembly decoder, and is the reference the assembly is fuzzed against.
func decodeBlockGo(dst, src, dict []byte) int {
	// Restrict capacities so we don't read or write out of bounds.
	dst = dst[:len(dst):len(dst)]
	src = src[:len(src):len(src)]

	const hasError = -2

	if len(src) == 0 {
		return hasError
	}

	var si, di uint
	for si < uint(len(src)) {
		// Literals and match lengths (token).
		b := uint(src[si])
		si++

		// Literals.
		if lLen := b >> 4; lLen > 0 {
			if lLen == 0xF {
				for {
					x := uint(src[si])
					if lLen += x; int(lLen) < 0 {
						return hasError
					}
					si++
					if x != 0xFF {
						break
					}
				}
			}
			if si+lLen > uint(len(src)) || di+lLen > uint(len(dst)) {
				return hasError
			}
			for i := uint(0); i < lLen; i++ {
				dst[di+i] = src[si+i]
			}
			si += lLen
			di += lLen
		}

		// Match.
		mLen := b & 0xF
		if si == uint(len(src)) && mLen == 0 {
			break
		} else if si >= uint(len(src)) {
			return hasError
		}
		mLen += minMatch

		offset := u16(src[si:])
		if offset == 0 {
			return hasError
		}
		si += 2

		if mLen >= 15+minMatch {
			for {
				x := uint(src[si])
				if mLen += x; int(mLen) < 0 {
					return hasError
				}
				si++
				if x != 0xFF {
					break
				}
			}
		}
		if di+mLen > uint(len(dst)) {
			return hasError
		}

		// Copy the match.
		if di < offset {
			// The match is beyond our block, meaning the first part
			// is in the dictionary.
			fromDict := dict[uint(len(dict))+di-offset:]
			n := uint(copy(dst[di:di+mLen], fromDict))
			di += n
			if mLen -= n; mLen == 0 {
				continue
			}
		}

		// The match may overlap the bytes it produces, so copy it forward
		// one byte at a time.
		for i := di - offset; mLen > 0; mLen-- {
			dst[di] = dst[i]
			di++
			i++
		}
	}

	return int(di)
}

func u16(p []byte) uint { return uint(binary.LittleEndian.Uint16(p)) }
