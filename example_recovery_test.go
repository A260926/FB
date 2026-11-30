package oggvorbis_test

import (
	"bytes"
	"fmt"
	"io"
	"os"

	ogg "github.com/jfreymuth/oggvorbis"
)

// ExampleNewRecoveringReader decodes a file through the recovering reader. For
// an undamaged stream the samples are identical to NewReader; a stream with a
// missing or corrupt page yields a silent gap instead of an error.
func ExampleNewRecoveringReader() {
	data, err := os.ReadFile("testdata/test.ogg")
	if err != nil {
		fmt.Println("read:", err)
		return
	}

	r, err := ogg.NewRecoveringReader(bytes.NewReader(data), ogg.RecoveryOptions{
		MaxScanBytes: 1 << 20, // how far to look for the page after a gap
		MaxGapFrames: 1 << 20, // largest gap to replace with silence
	})
	if err != nil {
		fmt.Println("open:", err)
		return
	}

	var frames int64
	peak := float32(0)
	buf := make([]float32, 1024)
	for {
		n, err := r.Read(buf)
		for _, v := range buf[:n] {
			if v < 0 {
				v = -v
			}
			if v > peak {
				peak = v
			}
		}
		frames += int64(n / r.Channels())
		if err == io.EOF {
			break
		}
		if err != nil {
			fmt.Println("read:", err)
			return
		}
	}

	fmt.Printf("frames=%d position=%d length=%d rate=%d channels=%d\n",
		frames, r.Position(), r.Length(), r.SampleRate(), r.Channels())
	fmt.Printf("peak>0.5: %t\n", peak > 0.5)

	// Output:
	// frames=44100 position=44100 length=44100 rate=44100 channels=1
	// peak>0.5: true
}
