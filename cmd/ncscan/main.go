// ncscan opens each netCDF file given on the command line, reads every
// variable and reports what happened together with the number of bytes the
// Go heap handed out while doing so.
//
//	go run ./cmd/ncscan file.nc [more.nc ...]
package main

import (
	"fmt"
	"os"
	"runtime"

	"github.com/batchatco/go-native-netcdf/netcdf"
)

func scan(path string) (nvars int, err error) {
	g, err := netcdf.Open(path)
	if err != nil {
		return 0, err
	}
	defer g.Close()
	for _, name := range g.ListVariables() {
		if _, err := g.GetVariable(name); err != nil {
			return nvars, fmt.Errorf("variable %q: %w", name, err)
		}
		nvars++
	}
	return nvars, nil
}

func main() {
	if len(os.Args) < 2 {
		fmt.Fprintln(os.Stderr, "usage: ncscan file.nc [more.nc ...]")
		os.Exit(2)
	}
	var before, after runtime.MemStats
	for _, path := range os.Args[1:] {
		runtime.GC()
		runtime.ReadMemStats(&before)
		n, err := scan(path)
		runtime.ReadMemStats(&after)
		alloc := float64(after.TotalAlloc-before.TotalAlloc) / (1 << 20)
		if err != nil {
			fmt.Printf("%s: error after %d variables: %v (allocated %.1f MiB)\n", path, n, err, alloc)
			continue
		}
		fmt.Printf("%s: %d variables read (allocated %.1f MiB)\n", path, n, alloc)
	}
}
