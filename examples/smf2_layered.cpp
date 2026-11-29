/*
 * libADLMIDI is a free Software MIDI synthesizer library with OPL3 emulation
 *
 * ADLMIDI Library API:   Copyright (c) 2015-2026 Vitaly Novichkov <admin@wohlnet.ru>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/*
 * Example: generate a format 2 Standard MIDI File with two independently timed
 * tracks, play it through the layered SMF2 mode of libADLMIDI and write the
 * non-zero stereo signed 16-bit little-endian PCM to the path given on the
 * command line.
 */

#include <adlmidi.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <cstdint>

namespace
{

typedef std::vector<unsigned char> Bytes;

void putBE(Bytes &b, unsigned value, unsigned size)
{
    for(unsigned i = size; i > 0; --i)
        b.push_back(static_cast<unsigned char>((value >> (8 * (i - 1))) & 0xFF));
}

void putTag(Bytes &b, const char *tag)
{
    for(unsigned i = 0; i < 4; ++i)
        b.push_back(static_cast<unsigned char>(tag[i]));
}

void putVLQ(Bytes &b, unsigned value)
{
    unsigned char tmp[4];
    unsigned n = 0;

    tmp[n++] = static_cast<unsigned char>(value & 0x7F);
    while((value >>= 7) != 0)
        tmp[n++] = static_cast<unsigned char>((value & 0x7F) | 0x80);

    while(n > 0)
        b.push_back(tmp[--n]);
}

void putTempo(Bytes &b, unsigned delta, unsigned tempo)
{
    putVLQ(b, delta);
    b.push_back(0xFF);
    b.push_back(0x51);
    b.push_back(0x03);
    putBE(b, tempo, 3);
}

void putEvent(Bytes &b, unsigned delta, unsigned status, unsigned a, unsigned c)
{
    putVLQ(b, delta);
    b.push_back(static_cast<unsigned char>(status));
    b.push_back(static_cast<unsigned char>(a));
    b.push_back(static_cast<unsigned char>(c));
}

void putProgram(Bytes &b, unsigned delta, unsigned program)
{
    putVLQ(b, delta);
    b.push_back(0xC0);
    b.push_back(static_cast<unsigned char>(program));
}

void putEnd(Bytes &b, unsigned delta)
{
    putVLQ(b, delta);
    b.push_back(0xFF);
    b.push_back(0x2F);
    b.push_back(0x00);
}

Bytes buildTrack(unsigned index)
{
    Bytes b;

    /* Two independent tempos, two different note patterns and two different
     * end positions. */
    putTempo(b, 0, index == 0 ? 500000 : 250000);
    putProgram(b, 0, index == 0 ? 0 : 16);
    putEvent(b, 0, 0xB0, 10, index == 0 ? 20 : 110);
    putEvent(b, 0, 0x90, index == 0 ? 60 : 72, 100);
    putEvent(b, 480, 0x80, index == 0 ? 60 : 72, 0);
    putEvent(b, 0, 0x90, index == 0 ? 64 : 76, 96);
    putEvent(b, index == 0 ? 480 : 720, 0x80, index == 0 ? 64 : 76, 0);
    putEnd(b, index == 0 ? 240 : 360);
    return b;
}

Bytes buildSMF2()
{
    Bytes b;

    putTag(b, "MThd");
    putBE(b, 6, 4);
    putBE(b, 2, 2);
    putBE(b, 2, 2);
    putBE(b, 480, 2);

    for(unsigned i = 0; i < 2; ++i)
    {
        Bytes t = buildTrack(i);
        putTag(b, "MTrk");
        putBE(b, static_cast<unsigned>(t.size()), 4);
        b.insert(b.end(), t.begin(), t.end());
    }

    return b;
}

} // namespace

int main(int argc, char **argv)
{
    if(argc != 2)
    {
        std::fprintf(stderr, "Usage: %s <output.pcm>\n", argv[0]);
        return 2;
    }

    Bytes midi = buildSMF2();

    ADL_MIDIPlayer *player = adl_init(48000);
    if(!player)
    {
        std::fprintf(stderr, "adl_init failed: %s\n", adl_errorString());
        return 1;
    }

    if(adl_switchEmulator(player, ADLMIDI_EMU_DOSBOX) != 0 ||
       adl_setNumChips(player, 4) < 0 ||
       adl_setBank(player, 0) < 0)
    {
        std::fprintf(stderr, "Failed to configure the player\n");
        adl_close(player);
        return 1;
    }

    adl_setLoopEnabled(player, 0);

    if(adl_setSMF2Layered(player, 1) != 0)
    {
        std::fprintf(stderr, "Failed to enable the layered SMF2 mode\n");
        adl_close(player);
        return 1;
    }

    if(adl_openData(player, midi.data(), static_cast<unsigned long>(midi.size())) != 0)
    {
        std::fprintf(stderr, "Failed to open the SMF2 data: %s\n", adl_errorInfo(player));
        adl_close(player);
        return 1;
    }

    std::vector<short> pcm;
    const int chunkFrames = 256;
    const int totalFrames = 48000 * 2; /* at most two seconds */
    int frames = 0;

    while(frames < totalFrames)
    {
        std::vector<short> block(static_cast<size_t>(chunkFrames) * 2, 0);
        int got = adl_play(player, chunkFrames * 2, block.data());

        if(got <= 0)
            break;

        pcm.insert(pcm.end(), block.begin(), block.begin() + got);
        frames += got / 2;
    }

    adl_close(player);

    if(frames < 256)
    {
        std::fprintf(stderr, "Not enough audio was produced (%d frames)\n", frames);
        return 1;
    }

    bool nonzero = false;
    for(size_t i = 0; i < pcm.size(); ++i)
    {
        if(pcm[i] != 0)
        {
            nonzero = true;
            break;
        }
    }

    if(!nonzero)
    {
        std::fprintf(stderr, "The produced audio is silent\n");
        return 1;
    }

    FILE *out = std::fopen(argv[1], "wb");
    if(!out)
    {
        std::fprintf(stderr, "Can't open the output file: %s\n", argv[1]);
        return 1;
    }

    /* Raw signed 16-bit little-endian stereo frames, without any header. */
    std::vector<unsigned char> bytes;
    bytes.reserve(pcm.size() * 2);

    for(size_t i = 0; i < pcm.size(); ++i)
    {
        uint16_t v = static_cast<uint16_t>(pcm[i]);
        bytes.push_back(static_cast<unsigned char>(v & 0xFF));
        bytes.push_back(static_cast<unsigned char>((v >> 8) & 0xFF));
    }

    size_t written = std::fwrite(bytes.data(), 1, bytes.size(), out);
    std::fclose(out);

    if(written != bytes.size())
    {
        std::fprintf(stderr, "Failed to write the output file\n");
        return 1;
    }

    std::printf("SMF2 layered example: %d frames written\n", frames);
    return 0;
}
