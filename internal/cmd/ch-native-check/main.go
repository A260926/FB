// Command ch-native-check decodes raw Native blocks (as produced by
// ch-native-dump or received from a server) and prints their rows.
//
//	go run ./internal/cmd/ch-native-check internal/cmd/ch-native-check/testdata/events.native
package main

import (
	"bytes"
	"flag"
	"fmt"
	"io"
	"os"
	"reflect"
	"runtime"

	"github.com/go-faster/errors"

	"github.com/ClickHouse/ch-go/proto"
)

const protocolVersion = 54451

// newColumn returns a column for the given type name. Types that column
// inference already supports are resolved through proto.ColAuto, nested
// arrays and typed maps are listed explicitly.
func newColumn(t string) (proto.Column, error) {
	switch t {
	case "Array(Array(UInt8))":
		return proto.NewArray[[]uint8](new(proto.ColUInt8).Array()), nil
	case "Array(Array(Int16))":
		return proto.NewArray[[]int16](new(proto.ColInt16).Array()), nil
	case "Array(Array(UInt32))":
		return proto.NewArray[[]uint32](new(proto.ColUInt32).Array()), nil
	case "Array(Array(Int64))":
		return proto.NewArray[[]int64](new(proto.ColInt64).Array()), nil
	case "Array(Array(String))":
		return proto.NewArray[[]string](new(proto.ColStr).Array()), nil
	case "Array(Array(Array(UInt32)))":
		return proto.NewArray[[][]uint32](proto.NewArray[[]uint32](new(proto.ColUInt32).Array())), nil
	case "Map(UInt64, Float64)":
		return proto.NewMap[uint64, float64](new(proto.ColUInt64), new(proto.ColFloat64)), nil
	case "Map(Int32, UInt32)":
		return proto.NewMap[int32, uint32](new(proto.ColInt32), new(proto.ColUInt32)), nil
	case "Map(String, UInt64)":
		return proto.NewMap[string, uint64](new(proto.ColStr), new(proto.ColUInt64)), nil
	case "Array(Map(UInt64, Float64))":
		return proto.NewArray[map[uint64]float64](proto.NewMap[uint64, float64](new(proto.ColUInt64), new(proto.ColFloat64))), nil
	}
	var auto proto.ColAuto
	if err := auto.Infer(proto.ColumnType(t)); err != nil {
		return nil, err
	}
	return auto.Data, nil
}

type column struct {
	name string
	data proto.Column
}

// result decodes whatever columns the block declares.
type result struct{ columns []column }

func (res *result) DecodeResult(r *proto.Reader, version int, b proto.Block) error {
	for i := 0; i < b.Columns; i++ {
		name, err := r.Str()
		if err != nil {
			return errors.Wrapf(err, "column [%d] name", i)
		}
		typ, err := r.Str()
		if err != nil {
			return errors.Wrapf(err, "column [%d] type", i)
		}
		col, err := newColumn(typ)
		if err != nil {
			return errors.Wrapf(err, "column %q", name)
		}
		if b.Rows > 0 {
			if s, ok := col.(proto.StateDecoder); ok {
				if err := s.DecodeState(r); err != nil {
					return errors.Wrapf(err, "%s state", name)
				}
			}
			if err := col.DecodeColumn(r, b.Rows); err != nil {
				return errors.Wrap(err, name)
			}
		}
		res.columns = append(res.columns, column{name: name, data: col})
	}
	return nil
}

func check(path string, maxRows int) error {
	data, err := os.ReadFile(path)
	if err != nil {
		return err
	}
	var (
		before, after runtime.MemStats
		blocks        []*result
		decodeErr     error
	)
	runtime.GC()
	runtime.ReadMemStats(&before)
	r := proto.NewReader(bytes.NewReader(data))
	for {
		var b proto.Block
		res := new(result)
		if err := b.DecodeRawBlock(r, protocolVersion, res); err != nil {
			if !errors.Is(err, io.EOF) || len(res.columns) > 0 {
				decodeErr = errors.Wrapf(err, "block %d", len(blocks))
			}
			break
		}
		blocks = append(blocks, res)
	}
	runtime.ReadMemStats(&after)

	fmt.Printf("== %s: %d bytes, %d block(s), decode allocated %d bytes\n",
		path, len(data), len(blocks), after.TotalAlloc-before.TotalAlloc)
	for bi, b := range blocks {
		for _, c := range b.columns {
			fmt.Printf("block %d column %s %s rows=%d\n", bi, c.name, c.data.Type(), c.data.Rows())
			row := reflect.ValueOf(c.data).MethodByName("Row")
			for i := 0; i < c.data.Rows(); i++ {
				v := row.Call([]reflect.Value{reflect.ValueOf(i)})[0].Interface()
				if i < maxRows {
					fmt.Printf("  [%d] %v\n", i, v)
				}
			}
		}
	}
	return decodeErr
}

func main() {
	maxRows := flag.Int("rows", 5, "rows to print per column")
	flag.Parse()
	failed := false
	for _, path := range flag.Args() {
		if err := check(path, *maxRows); err != nil {
			fmt.Printf("error: %v\n", err)
			failed = true
		}
	}
	if failed {
		os.Exit(1)
	}
}
