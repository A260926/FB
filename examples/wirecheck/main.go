// Copyright 2013-2015 go-diameter authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// wirecheck replays a batch of Gy and S6a traffic over a loopback TCP
// connection and reads it back with diam.ReadMessage straight off the
// socket, the way examples/bare does. It reports how many messages came back
// intact compared with decoding the same bytes from memory, how many reads
// the receiving side issued, and how much it allocated.
//
//	go run ./examples/wirecheck                 # MTU-sized segments
//	go run ./examples/wirecheck -seg 0          # one write for the whole batch
//	go run ./examples/wirecheck -seg 7 -seed 3  # tiny segments
//	go run ./examples/wirecheck -cut            # peer sends a header and hangs up
package main

import (
	"bytes"
	"encoding/binary"
	"flag"
	"fmt"
	"io"
	"log"
	"math/rand"
	"net"
	"runtime"
	"time"

	"github.com/fiorix/go-diameter/v4/diam"
	"github.com/fiorix/go-diameter/v4/diam/avp"
	"github.com/fiorix/go-diameter/v4/diam/datatype"
	"github.com/fiorix/go-diameter/v4/diam/dict"
)

const tgpp = 10415

func main() {
	n := flag.Int("n", 400, "number of messages")
	seg := flag.Int("seg", 1460, "max bytes per TCP write (0 = single write)")
	seed := flag.Int64("seed", 1, "random seed")
	apns := flag.Int("apns", 6, "APN configurations per subscription")
	gap := flag.Duration("gap", 30*time.Microsecond, "pause between TCP writes")
	cut := flag.Bool("cut", false, "send the start of a large message, then close")
	flag.Parse()

	if *cut {
		runCut()
		return
	}
	r := rand.New(rand.NewSource(*seed))
	var batch bytes.Buffer
	for i := 0; i < *n; i++ {
		if i%3 == 2 {
			batch.Write(ula(r, 1+r.Intn(*apns)))
		} else {
			batch.Write(ccr(r, 1+r.Intn(12)))
		}
	}
	data := batch.Bytes()

	// Reference: decode the same bytes from memory.
	want := decodeAll(bytes.NewReader(data))

	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		log.Fatal(err)
	}
	defer ln.Close()
	go send(ln.Addr().String(), data, *seg, *gap, r.Int63())
	conn, err := ln.Accept()
	if err != nil {
		log.Fatal(err)
	}
	defer conn.Close()
	cr := &countingConn{Conn: conn}

	runtime.GC()
	var before, after runtime.MemStats
	runtime.ReadMemStats(&before)
	start := time.Now()
	msgs, errs := readAll(cr)
	elapsed := time.Since(start)
	runtime.ReadMemStats(&after)
	got := dumpAll(msgs, errs)

	same, failed := 0, 0
	for i := range want {
		if i < len(got) && got[i].dump == want[i].dump {
			same++
		}
		if i < len(got) && got[i].err != nil {
			failed++
		}
	}
	fmt.Printf("messages sent:        %d (%d bytes)\n", len(want), len(data))
	fmt.Printf("messages received:    %d\n", len(got))
	fmt.Printf("identical to memory:  %d\n", same)
	fmt.Printf("returned an error:    %d\n", failed)
	fmt.Printf("conn reads:           %d (%.1f per message)\n", cr.reads, float64(cr.reads)/float64(len(want)))
	fmt.Printf("heap allocated:       %d bytes (%.0f per message)\n", after.TotalAlloc-before.TotalAlloc,
		float64(after.TotalAlloc-before.TotalAlloc)/float64(len(want)))
	fmt.Printf("elapsed:              %v\n", elapsed)
	for i := range want {
		if i < len(got) && got[i].dump != want[i].dump {
			fmt.Printf("first difference at message %d: %v\n", i, got[i].err)
			break
		}
	}
}

type result struct {
	dump string
	err  error
}

func decodeAll(r io.Reader) []result {
	msgs, errs := readAll(r)
	return dumpAll(msgs, errs)
}

func readAll(r io.Reader) ([]*diam.Message, []error) {
	var msgs []*diam.Message
	var errs []error
	for {
		m, err := diam.ReadMessage(r, dict.Default)
		if m == nil {
			return msgs, errs
		}
		msgs, errs = append(msgs, m), append(errs, err)
		if err != nil && err != m.DecodeErr {
			return msgs, errs
		}
	}
}

func dumpAll(msgs []*diam.Message, errs []error) []result {
	out := make([]result, len(msgs))
	for i, m := range msgs {
		out[i] = result{dump: m.String(), err: errs[i]}
	}
	return out
}

func send(addr string, data []byte, seg int, gap time.Duration, s int64) {
	c, err := net.Dial("tcp", addr)
	if err != nil {
		log.Fatal(err)
	}
	defer c.Close()
	if tc, ok := c.(*net.TCPConn); ok {
		tc.SetNoDelay(true)
	}
	if seg <= 0 {
		c.Write(data)
		return
	}
	r := rand.New(rand.NewSource(s))
	for off := 0; off < len(data); {
		k := 1 + r.Intn(seg)
		if off+k > len(data) {
			k = len(data) - off
		}
		if _, err := c.Write(data[off : off+k]); err != nil {
			log.Fatal(err)
		}
		off += k
		if gap > 0 {
			time.Sleep(gap)
		}
	}
}

type countingConn struct {
	net.Conn
	reads int
}

func (c *countingConn) Read(p []byte) (int, error) {
	c.reads++
	return c.Conn.Read(p)
}

func runCut() {
	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		log.Fatal(err)
	}
	defer ln.Close()
	go func() {
		c, err := net.Dial("tcp", ln.Addr().String())
		if err != nil {
			log.Fatal(err)
		}
		// An S6a answer whose Subscription-Data announces ~16 MB; the
		// peer goes away after the first few hundred bytes.
		b := ula(rand.New(rand.NewSource(1)), 3)
		l := 0xfffff0
		b[1], b[2], b[3] = byte(l>>16), byte(l>>8), byte(l)
		for off := 20; off+8 <= len(b); {
			n := int(b[off+5])<<16 | int(b[off+6])<<8 | int(b[off+7])
			if binary.BigEndian.Uint32(b[off:]) == avp.SubscriptionData {
				n = l - off
				b[off+5], b[off+6], b[off+7] = byte(n>>16), byte(n>>8), byte(n)
				break
			}
			off += (n + 3) &^ 3
		}
		c.Write(b)
		c.Close()
	}()
	conn, err := ln.Accept()
	if err != nil {
		log.Fatal(err)
	}
	defer conn.Close()
	runtime.GC()
	var before, after runtime.MemStats
	runtime.ReadMemStats(&before)
	_, err = diam.ReadMessage(conn, dict.Default)
	runtime.ReadMemStats(&after)
	fmt.Printf("read error:      %v\n", err)
	fmt.Printf("heap allocated:  %d bytes\n", after.TotalAlloc-before.TotalAlloc)
}

func ccr(r *rand.Rand, nmscc int) []byte {
	m := diam.NewRequest(diam.CreditControl, 4, dict.Default)
	m.NewAVP(avp.SessionID, avp.Mbit, 0, datatype.UTF8String(fmt.Sprintf("pgw.example.net;%d;%x", r.Intn(1e6), r.Int63n(1<<uint(4+r.Intn(40))))))
	m.NewAVP(avp.OriginHost, avp.Mbit, 0, datatype.DiameterIdentity("pgw.example.net"))
	m.NewAVP(avp.OriginRealm, avp.Mbit, 0, datatype.DiameterIdentity("example.net"))
	m.NewAVP(avp.DestinationRealm, avp.Mbit, 0, datatype.DiameterIdentity("ocs.net"))
	m.NewAVP(avp.AuthApplicationID, avp.Mbit, 0, datatype.Unsigned32(4))
	m.NewAVP(avp.CCRequestType, avp.Mbit, 0, datatype.Enumerated(2))
	m.NewAVP(avp.CCRequestNumber, avp.Mbit, 0, datatype.Unsigned32(r.Intn(100)))
	m.NewAVP(avp.UserName, avp.Mbit, 0, datatype.UTF8String(fmt.Sprintf("u%d", r.Intn(1<<uint(r.Intn(30))))))
	for i := 0; i < nmscc; i++ {
		m.NewAVP(avp.MultipleServicesCreditControl, avp.Mbit, 0, &diam.GroupedAVP{AVP: []*diam.AVP{
			diam.NewAVP(avp.RatingGroup, avp.Mbit, 0, datatype.Unsigned32(r.Intn(1000))),
			diam.NewAVP(avp.UsedServiceUnit, avp.Mbit, 0, &diam.GroupedAVP{AVP: []*diam.AVP{
				diam.NewAVP(avp.CCTotalOctets, avp.Mbit, 0, datatype.Unsigned64(r.Int63())),
				diam.NewAVP(avp.CCTime, avp.Mbit, 0, datatype.Unsigned32(r.Intn(3600))),
			}}),
		}})
	}
	b, err := m.Serialize()
	if err != nil {
		log.Fatal(err)
	}
	return b
}

func ula(r *rand.Rand, napn int) []byte {
	m := diam.NewMessage(diam.UpdateLocation, 0, 16777251, r.Uint32(), r.Uint32(), dict.Default)
	m.NewAVP(avp.SessionID, avp.Mbit, 0, datatype.UTF8String(fmt.Sprintf("hss.example.net;%d", r.Intn(1e9))))
	m.NewAVP(avp.ResultCode, avp.Mbit, 0, datatype.Unsigned32(2001))
	m.NewAVP(avp.OriginHost, avp.Mbit, 0, datatype.DiameterIdentity("hss.example.net"))
	m.NewAVP(avp.OriginRealm, avp.Mbit, 0, datatype.DiameterIdentity("example.net"))
	var list []*diam.AVP
	for i := 0; i < napn; i++ {
		msisdn := make([]byte, 1+r.Intn(9))
		r.Read(msisdn)
		list = append(list, diam.NewAVP(avp.APNConfiguration, avp.Mbit|avp.Vbit, tgpp, &diam.GroupedAVP{AVP: []*diam.AVP{
			diam.NewAVP(avp.ContextIdentifier, avp.Mbit|avp.Vbit, tgpp, datatype.Unsigned32(i+1)),
			diam.NewAVP(avp.ServiceSelection, avp.Mbit, 0, datatype.UTF8String(fmt.Sprintf("apn%d.example", r.Intn(1<<uint(r.Intn(20)))))),
			diam.NewAVP(avp.EPSSubscribedQoSProfile, avp.Mbit|avp.Vbit, tgpp, &diam.GroupedAVP{AVP: []*diam.AVP{
				diam.NewAVP(avp.QoSClassIdentifier, avp.Mbit|avp.Vbit, tgpp, datatype.Enumerated(9)),
				diam.NewAVP(avp.AllocationRetentionPriority, avp.Mbit|avp.Vbit, tgpp, &diam.GroupedAVP{AVP: []*diam.AVP{
					diam.NewAVP(avp.PriorityLevel, avp.Mbit|avp.Vbit, tgpp, datatype.Unsigned32(8)),
				}}),
			}}),
			diam.NewAVP(avp.VisitedNetworkIdentifier, avp.Mbit|avp.Vbit, tgpp, datatype.OctetString(msisdn)),
		}}))
	}
	m.NewAVP(avp.SubscriptionData, avp.Mbit|avp.Vbit, tgpp, &diam.GroupedAVP{AVP: []*diam.AVP{
		diam.NewAVP(avp.APNConfigurationProfile, avp.Mbit|avp.Vbit, tgpp, &diam.GroupedAVP{AVP: list}),
	}})
	b, err := m.Serialize()
	if err != nil {
		log.Fatal(err)
	}
	return b
}
