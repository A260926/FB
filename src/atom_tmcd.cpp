/*
 * The contents of this file are subject to the Mozilla Public
 * License Version 1.1 (the "License"); you may not use this file
 * except in compliance with the License. You may obtain a copy of
 * the License at http://www.mozilla.org/MPL/
 *
 * Software distributed under the License is distributed on an "AS
 * IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or
 * implied. See the License for the specific language governing
 * rights and limitations under the License.
 */

#include "src/impl.h"

namespace mp4v2 {
namespace impl {

///////////////////////////////////////////////////////////////////////////////

// QuickTime timecode sample description.
//
// Fixed layout (QTFF "Timecode Sample Description"), 22 bytes after the
// atom header:
//
//   6 bytes  reserved
//   u16      data reference index
//   u32      flags (bit 31 counter, bit 30 24-hour-max, bit 29 drop-frame)
//   u32      time scale
//   u32      frame duration
//   u8       number of frames per second (numFrames)
//   u8       reserved
//
// Any trailing bytes (for example the optional source-name "name" extension)
// are kept verbatim in an opaque bytes property so the original data is
// preserved without interpreting it.
MP4TmcdDescAtom::MP4TmcdDescAtom(MP4File &file)
        : MP4Atom(file, "tmcd")
{
    AddReserved(*this, "reserved1", 6); /* 0 */

    AddProperty( /* 1 */
        new MP4Integer16Property(*this, "dataReferenceIndex"));

    AddProperty( /* 2 */
        new MP4Integer32Property(*this, "flags"));

    AddProperty( /* 3 */
        new MP4Integer32Property(*this, "timeScale"));

    AddProperty( /* 4 */
        new MP4Integer32Property(*this, "frameDuration"));

    AddProperty( /* 5 */
        new MP4Integer8Property(*this, "numFrames"));

    AddReserved(*this, "reserved2", 1); /* 6 */

    // optional, variable-size extension data (e.g. source-name box)
    m_pExtension = new MP4BytesProperty(*this, "extension");
    AddProperty(m_pExtension); /* 7 */
}

void MP4TmcdDescAtom::Read()
{
    // The fixed portion above occupies 22 bytes; keep whatever follows it
    // untouched instead of rejecting the description as malformed.
    if (m_size < 22)
        throw new EXCEPTION("tmcd sample description is too small");
    m_pExtension->SetValueSize(m_size - 22);

    MP4Atom::Read();
}

///////////////////////////////////////////////////////////////////////////////

}
} // namespace mp4v2::impl
