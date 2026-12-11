// Command unpackstat decodes a few representative DNS responses many times and
// prints how much heap and time a single Msg.Unpack costs for each of them.
//
//	go run ./cmd/unpackstat
package main

import (
	"fmt"
	"os"
	"runtime"
	"strings"
	"text/tabwriter"
	"time"

	"github.com/miekg/dns"
)

func must(rr dns.RR, err error) dns.RR {
	if err != nil {
		panic(err)
	}
	return rr
}

func cdnAnswer() []byte {
	m := new(dns.Msg)
	m.SetQuestion("www.example.com.", dns.TypeA)
	m.Response, m.Compress = true, true
	m.Answer = append(m.Answer,
		must(dns.NewRR("www.example.com. 300 IN CNAME www.example.com.edge.example.net.")),
		must(dns.NewRR("www.example.com.edge.example.net. 60 IN CNAME e7.b.example-edge.net.")))
	for i := 0; i < 6; i++ {
		m.Answer = append(m.Answer, must(dns.NewRR(fmt.Sprintf("e7.b.example-edge.net. 20 IN A 203.0.113.%d", i+10))))
	}
	m.SetEdns0(1232, false)
	b, err := m.Pack()
	if err != nil {
		panic(err)
	}
	return b
}

func longName(labels int) string {
	var sb strings.Builder
	for i := 0; i < labels; i++ {
		sb.WriteByte(byte('a' + i%26))
		sb.WriteByte('.')
	}
	return sb.String()
}

// sameOwner: many records whose owner is one long, compressed name.
func sameOwner() []byte {
	name := longName(110)
	m := new(dns.Msg)
	m.SetQuestion(name, dns.TypeA)
	m.Response, m.Compress = true, true
	for i := 0; i < 250; i++ {
		m.Answer = append(m.Answer, must(dns.NewRR(fmt.Sprintf("%s 30 IN A 192.0.2.%d", name, i%250))))
	}
	b, err := m.Pack()
	if err != nil {
		panic(err)
	}
	return b
}

// manyHosts: many distinct short host labels under one long, compressed suffix.
func manyHosts() []byte {
	suffix := longName(110)
	m := new(dns.Msg)
	m.SetQuestion(suffix, dns.TypeA)
	m.Response, m.Compress = true, true
	for i := 0; i < 250; i++ {
		m.Answer = append(m.Answer, must(dns.NewRR(fmt.Sprintf("h%d.%s 30 IN A 198.51.100.%d", i, suffix, i%250))))
	}
	b, err := m.Pack()
	if err != nil {
		panic(err)
	}
	return b
}

var sink *dns.Msg

func measure(b []byte) (allocs, bytes float64, per time.Duration, n int) {
	dec := func() {
		m := new(dns.Msg)
		if err := m.Unpack(b); err != nil {
			panic(err)
		}
		sink = m
	}
	for i := 0; i < 50; i++ {
		dec()
	}
	const N = 500
	runtime.GC()
	var a, c runtime.MemStats
	runtime.ReadMemStats(&a)
	st := time.Now()
	for i := 0; i < N; i++ {
		dec()
	}
	el := time.Since(st)
	runtime.ReadMemStats(&c)
	return float64(c.Mallocs-a.Mallocs) / N, float64(c.TotalAlloc-a.TotalAlloc) / N, el / N, len(sink.Answer)
}

func main() {
	tw := tabwriter.NewWriter(os.Stdout, 0, 4, 2, ' ', 0)
	fmt.Fprintln(tw, "response\twire bytes\tanswers\tallocs/msg\theap bytes/msg\theap/wire\ttime/msg")
	for _, c := range []struct {
		name string
		b    []byte
	}{{"cdn-answer", cdnAnswer()}, {"same-owner", sameOwner()}, {"many-hosts", manyHosts()}} {
		al, by, per, n := measure(c.b)
		fmt.Fprintf(tw, "%s\t%d\t%d\t%.0f\t%.0f\t%.1fx\t%v\n", c.name, len(c.b), n, al, by, by/float64(len(c.b)), per)
	}
	tw.Flush()
}
