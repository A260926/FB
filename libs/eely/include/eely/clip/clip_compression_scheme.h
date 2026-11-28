#pragma once

#include <gsl/util>

namespace eely {
// Describes different ways of compression appliable to a clip.
enum class clip_compression_scheme {
  // Clip data is not compressed, all data is played as is.
  // Optimized for forward playback.
  none,

  // Clip data is compressed into fixed number of bits.
  // Optimized for forward playback.
  fixed,

  // Clip is compressed using ACL library.
  acl,

  // Clip data is compressed into the same fixed bits stream as `fixed`,
  // but is cooked together with sparse decoding checkpoints
  // that allow seeking backwards without replaying the whole stream.
  fixed_seek
};

namespace internal {
static constexpr gsl::index bits_clip_compression_scheme = 2;
}
}  // namespace eely