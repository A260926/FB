package mpeg2

import (
	"bytes"
	"testing"
)

func TestLossyDropRule(t *testing.T) {
	frames, _ := feedFile(t, "../testdata/lossy_link.ts")
	h264, aac, ok := extractReference(t, "../testdata/lossy_link.ts")
	if !ok {
		t.Skip("ffmpeg unavailable")
	}
	refV, refA := refFrames(h264, aac)
	var gotV, gotA [][]byte
	for _, f := range frames {
		switch f.cid {
		case TS_STREAM_H264:
			gotV = append(gotV, f.b)
		case TS_STREAM_AAC:
			gotA = append(gotA, f.b)
		}
	}
	checkRuns := func(name string, got, ref [][]byte) {
		emitted := make([]bool, len(ref))
		r := 0
		for _, g := range got {
			for r < len(ref) {
				if bytes.Equal(g, ref[r]) {
					emitted[r] = true
					r++
					break
				}
				r++
			}
		}
		var dropped []int
		for i, e := range emitted {
			if !e {
				dropped = append(dropped, i)
			}
		}
		t.Logf("%s: emitted=%d/%d dropped indices=%v", name, len(got), len(ref), dropped)
		run := 0
		for i := 0; i <= len(emitted); i++ {
			missed := i < len(emitted) && !emitted[i]
			if missed {
				run++
			} else {
				if run > 2 {
					t.Fatalf("%s: dropped run of %d frames ending at %d exceeds damaged+predecessor limit", name, run, i)
				}
				run = 0
			}
		}
	}
	checkRuns("video", gotV, refV)
	checkRuns("audio", gotA, refA)
}
