/****************************************************************************
** libmatroska : parse Matroska files, see https://www.matroska.org/
**
** This file is part of libmatroska.
**
** This library is free software; you can redistribute it and/or
** modify it under the terms of the GNU Lesser General Public
** License as published by the Free Software Foundation; either
** version 2.1 of the License, or (at your option) any later version.
**
** This library is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
** Lesser General Public License for more details.
**
** You should have received a copy of the GNU Lesser General Public
** License along with this library; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02150-1301  USA
**
** See http://www.gnu.org/licenses/lgpl-2.1.html for LGPL licensing information.
** Contact license@matroska.org if any conditions of this licensing are
** not clear to you.
**
**********************************************************************/

/*!
  \file
  \brief Ordered chapter playback across several linked Matroska sources
  \author libmatroska contributors
*/
#ifndef LIBMATROSKA_ORDERED_READER_H
#define LIBMATROSKA_ORDERED_READER_H

#include "matroska/KaxConfig.h"

#include <ebml/IOCallback.h>

#include <cstddef>
#include <cstdint>
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace libmatroska {

/*!
  \class KaxOrderedReader
  \brief Play several linked Matroska files through Matroska ordered chapters
         without muxing them into a single file.

  The reader opens a set of seekable, finite Matroska segments, validates the
  requested ordered edition up front and only keeps metadata plus frame file
  offsets in memory. Frame payloads are re-read from the original IO on every
  ReadNext() call.
*/
class MATROSKA_DLL_API KaxOrderedReader {
public:
  enum class Status { Ok, End, Error };
  enum class Kind { Config, Frame };

  struct Packet {
    Kind kind{Kind::Frame};
    std::size_t source_index{0};
    std::size_t chapter_index{0};
    std::uint64_t track_number{0};
    std::uint64_t source_ns{0};
    std::uint64_t program_ns{0};
    std::uint64_t duration_ns{0};
    std::uint64_t visible_begin_ns{0};
    std::uint64_t visible_duration_ns{0};
    bool keyframe{false};
    std::vector<std::uint8_t> data;
  };

  KaxOrderedReader() = default;
  ~KaxOrderedReader();

  KaxOrderedReader(const KaxOrderedReader &) = delete;
  KaxOrderedReader &operator=(const KaxOrderedReader &) = delete;

  /*!
    \brief Validate all sources, the ordered edition and the selected track.
    \param sources      seekable finite Matroska files, shared with the caller
    \param rootSource   index of the source holding the edition to play
    \param editionUID   UID of the unique ordered edition to use
    \param trackUID     UID of the unique video track to read in each source
    \param out          reset to nullptr on failure, the new reader on success
    \return true on success, false (with \p out reset) on any validation error
  */
  static bool Open(const std::vector<std::shared_ptr<libebml::IOCallback>> &sources,
                   std::size_t rootSource,
                   std::uint64_t editionUID,
                   std::uint64_t trackUID,
                   std::unique_ptr<KaxOrderedReader> &out);

  /*!
    \brief Move to a program position, re-emitting a Config packet and the
           keyframe preroll on the next ReadNext() calls.
    \param programNS position in program time; DurationNS() is valid and ends
                     playback, anything greater fails without changing state
    \return false when the position is out of range or an IO error occurred
  */
  bool Seek(std::uint64_t programNS);

  /*!
    \brief Read the next Config or Frame packet.
    An Error leaves the output packet and the logical cursor untouched, so the
    same event is retried once the underlying IO works again.
  */
  Status ReadNext(Packet &out);

  std::uint64_t DurationNS() const;

private:
  struct Impl;
  std::unique_ptr<Impl> pimpl;
};

namespace ordered_detail {

//! One indexed frame of the selected video track; payload stays on disk.
struct FrameRecord {
  std::uint64_t fileOffset{0};   //!< absolute position of the frame payload
  std::uint32_t payloadSize{0};  //!< payload size in bytes
  std::uint64_t sourceNS{0};     //!< frame start in source time (nanoseconds)
  std::uint64_t durationNS{0};   //!< frame duration (nanoseconds)
  bool keyframe{false};
};

//! A top-level ChapterAtom as stored in the root edition.
struct RawChapter {
  std::size_t chapterIndex{0};       //!< zero based ordinal among all top level atoms
  bool enabled{true};
  std::uint64_t beginNS{0};
  std::uint64_t endNS{0};
  bool hasSegmentUID{false};
  std::array<std::uint8_t, 16> segmentUID{};
};

//! Everything remembered about one opened source.
struct SourceIndex {
  std::array<std::uint8_t, 16> segmentUID{};
  std::uint64_t timecodeScale{1000000};
  std::uint64_t trackNumber{0};
  std::string codecID;
  std::uint32_t pixelWidth{0};
  std::uint32_t pixelHeight{0};
  std::vector<std::uint8_t> codecPrivate;
  std::vector<FrameRecord> frames;
};

struct ParsedSource {
  SourceIndex index;
  bool editionFound{false};
  bool editionOrdered{false};
  std::vector<RawChapter> chapters; //!< populated for the root source only
};

/*!
  \brief Scan one finite Matroska source and validate its selected video track.
  Only element headers are read; frame payloads are never pulled into memory.
  When \p wantChapters is true the requested edition is parsed and validated as
  well (root source only). Throws std::runtime_error on validation failure.
*/
ParsedSource ParseSource(const std::shared_ptr<libebml::IOCallback> &io,
                         std::uint64_t trackUID,
                         std::uint64_t editionUID,
                         bool wantChapters);

} // namespace ordered_detail

} // namespace libmatroska

#endif // LIBMATROSKA_ORDERED_READER_H
