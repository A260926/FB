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
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
**
** See http://www.gnu.org/licenses/lgpl-2.1.html for LGPL licensing information.
** Contact license@matroska.org if any conditions of this licensing are
** not clear to you.
**
**********************************************************************/

/*!
  \file
  \brief Dump an ordered chapter program as a plain text manifest.

  Usage: ordered_reader MANIFEST ROOT_SOURCE EDITION_UID TRACK_UID INPUT...
*/
#include "matroska/KaxOrderedReader.h"

#include "ebml/StdIOCallback.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

std::uint64_t parseUInt64(const char *text) {
  char *end = nullptr;
  const unsigned long long value = std::strtoull(text, &end, 10);
  if (end == text || *end != '\0')
    throw std::runtime_error(std::string("invalid integer argument: ") + text);
  return static_cast<std::uint64_t>(value);
}

} // namespace

int main(int argc, char **argv) {
  try {
    if (argc < 6) {
      std::cerr << "usage: " << (argc > 0 ? argv[0] : "ordered_reader")
                << " MANIFEST ROOT_SOURCE EDITION_UID TRACK_UID INPUT...\n";
      return 2;
    }

    const char *manifestPath = argv[1];
    const std::size_t rootSource = static_cast<std::size_t>(parseUInt64(argv[2]));
    const std::uint64_t editionUID = parseUInt64(argv[3]);
    const std::uint64_t trackUID = parseUInt64(argv[4]);

    std::vector<std::shared_ptr<libebml::IOCallback>> sources;
    for (int i = 5; i < argc; ++i)
      sources.push_back(std::make_shared<libebml::StdIOCallback>(argv[i], MODE_READ));

    if (rootSource >= sources.size()) {
      std::cerr << "root source index is out of range\n";
      return 2;
    }

    std::unique_ptr<libmatroska::KaxOrderedReader> reader;
    if (!libmatroska::KaxOrderedReader::Open(sources, rootSource, editionUID, trackUID, reader) ||
        !reader) {
      std::cerr << "failed to open the ordered sources\n";
      return 1;
    }

    std::ofstream manifest(manifestPath, std::ios::binary | std::ios::trunc);
    if (!manifest) {
      std::cerr << "cannot create manifest: " << manifestPath << "\n";
      return 1;
    }

    using Reader = libmatroska::KaxOrderedReader;
    Reader::Packet packet;
    while (true) {
      const Reader::Status status = reader->ReadNext(packet);
      if (status == Reader::Status::End)
        break;
      if (status == Reader::Status::Error) {
        std::cerr << "read error\n";
        return 1;
      }
      if (packet.kind == Reader::Kind::Config) {
        manifest << "C " << packet.chapter_index << ' ' << packet.source_index << ' '
                 << packet.track_number << ' ' << packet.source_ns << ' '
                 << packet.program_ns << ' ' << packet.data.size() << '\n';
      } else {
        manifest << "F " << packet.chapter_index << ' ' << packet.source_index << ' '
                 << packet.track_number << ' ' << packet.source_ns << ' '
                 << packet.program_ns << ' ' << packet.duration_ns << ' '
                 << packet.visible_begin_ns << ' ' << packet.visible_duration_ns << ' '
                 << packet.data.size() << '\n';
      }
    }
    if (!manifest.flush())
      return 1;
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
