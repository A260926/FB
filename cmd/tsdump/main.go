// tsdump demuxes an MPEG-TS file with go-mpeg2 and prints one line per
// delivered frame, followed by a summary line.
package main

import (
	"bufio"
	"fmt"
	"hash/crc32"
	"os"

	mpeg2 "github.com/yapingcat/gomedia/go-mpeg2"
)

func streamName(cid mpeg2.TS_STREAM_TYPE) string {
	switch cid {
	case mpeg2.TS_STREAM_H264:
		return "h264"
	case mpeg2.TS_STREAM_H265:
		return "h265"
	case mpeg2.TS_STREAM_AAC:
		return "aac"
	case mpeg2.TS_STREAM_AUDIO_MPEG1, mpeg2.TS_STREAM_AUDIO_MPEG2:
		return "mp3"
	}
	return fmt.Sprintf("0x%02x", uint8(cid))
}

func main() {
	if len(os.Args) < 2 {
		fmt.Fprintln(os.Stderr, "usage: tsdump <file.ts>")
		os.Exit(2)
	}
	f, err := os.Open(os.Args[1])
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	defer f.Close()

	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	frames := 0
	demuxer := mpeg2.NewTSDemuxer()
	demuxer.OnFrame = func(cid mpeg2.TS_STREAM_TYPE, frame []byte, pts uint64, dts uint64) {
		frames++
		fmt.Fprintf(out, "%s pts=%d dts=%d len=%d crc=%08x\n", streamName(cid), pts, dts, len(frame), crc32.ChecksumIEEE(frame))
	}
	err = demuxer.Input(bufio.NewReader(f))
	fmt.Fprintf(out, "frames=%d err=%v\n", frames, err)
}
