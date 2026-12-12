package main

import (
	"fmt"

	"github.com/rsned/stats/correlation"
)

func main() {
	x := []uint64{11, 12, 16, 19, 20, 23}
	y := []uint64{8, 14, 9, 21, 18, 20}
	value, err := correlation.Pearsons(x, y)
	fmt.Printf("native: r=%.12g err=%v\n", value, err)
	for i := range x {
		x[i] += 1 << 63
		y[i] += 1 << 62
	}
	value, err = correlation.Pearsons(x, y)
	fmt.Printf("shifted counters: r=%.12g err=%v\n", value, err)
	value, err = correlation.Pearsons([]float64{1e-150, 2e-150, 3e-150},
		[]float64{7e-150, 8e-150, 9e-150})
	fmt.Printf("small units: r=%.12g err=%v\n", value, err)
}
