package dhcpv4

import (
	"bytes"
	"testing"

	"github.com/stretchr/testify/require"
)

func TestOverloadCaptureParsing(t *testing.T) {
	pkts := loadCaptures(t)
	d, err := FromBytes(pkts["pxe-offer-overload.hex"])
	require.NoError(t, err)

	// Both legacy fields are overloaded, so they must not be surfaced as
	// garbled host name / boot file strings.
	require.Equal(t, "", d.ServerHostName)
	require.Equal(t, "", d.BootFileName)

	// Option 60 only exists in the main option area.
	require.Equal(t, "PXEClient", d.ClassIdentifier())

	// Option 43 is split over all three areas: 200 bytes in the main area,
	// 70 in the file area and 20 in the sname area. RFC 3397 requires
	// concatenation in area order main, file, sname.
	vs := d.GetOneOption(OptionVendorSpecificInformation)
	require.Len(t, vs, 290)
	// Main area payload: 0x20..0xe7.
	require.Equal(t, byte(0x20), vs[0])
	require.Equal(t, byte(0xe7), vs[199])
	// File area payload: starts 0xe8, ends 0x2d.
	require.Equal(t, byte(0xe8), vs[200])
	require.Equal(t, byte(0x2d), vs[269])
	// Sname area payload: 0x2e..0x41.
	require.Equal(t, byte(0x2e), vs[270])
	require.Equal(t, byte(0x41), vs[289])

	// Options living only in the overloaded file area are still parsed.
	require.Equal(t, "10.20.0.2", d.TFTPServerName())
	require.Equal(t, "boot/x86_64/pxelinux.0", d.BootFileNameOption())
}

func TestBadCapturesRejected(t *testing.T) {
	pkts := loadCaptures(t)
	for _, name := range []string{"bad-overload-value.hex", "bad-sname-overrun.hex"} {
		_, err := FromBytes(pkts[name])
		require.Errorf(t, err, "%s must be rejected", name)
	}
}

func TestOverloadRoundTrip(t *testing.T) {
	pkts := loadCaptures(t)
	for _, name := range []string{"pxe-offer-overload.hex", "relay-ack.hex"} {
		t.Run(name, func(t *testing.T) {
			d, err := FromBytes(pkts[name])
			require.NoError(t, err)
			d2, err := FromBytes(d.ToBytes())
			require.NoError(t, err)
			require.Equal(t, d, d2)
		})
	}
}

func TestParseIsolatesReceiveBuffer(t *testing.T) {
	pkts := loadCaptures(t)
	raw := append([]byte(nil), pkts["relay-ack.hex"]...)
	d, err := FromBytes(raw)
	require.NoError(t, err)

	before := append([]byte(nil), d.GetOneOption(OptionDomainName)...)
	// Reuse the receive buffer for unrelated contents.
	for i := range raw {
		raw[i] = 0xff
	}
	require.Equal(t, before, d.GetOneOption(OptionDomainName))
	require.Equal(t, "dhcp-a", d.ServerHostName)
}

func TestParseIsolatesOptionMutation(t *testing.T) {
	pkts := loadCaptures(t)
	d1, err := FromBytes(pkts["relay-ack.hex"])
	require.NoError(t, err)
	d2, err := FromBytes(append([]byte(nil), pkts["relay-ack.hex"]...))
	require.NoError(t, err)

	original := append([]byte(nil), d1.GetOneOption(OptionDomainName)...)
	d1.UpdateOption(OptGeneric(OptionDomainName, []byte("changed.example")))
	require.Equal(t, original, d2.GetOneOption(OptionDomainName))
}

func TestTruncatedPacketsDoNotPanic(t *testing.T) {
	// Any truncation, including length fields claiming bytes past their
	// area, must return an error rather than panic.
	pkts := loadCaptures(t)
	for _, name := range []string{"relay-ack.hex", "pxe-offer-overload.hex"} {
		raw := pkts[name]
		for n := range min(240, len(raw)) {
			truncated := raw[:n]
			require.NotPanics(t, func() {
				_, _ = FromBytes(truncated)
			})
		}
	}
}

func TestOverloadValueValidation(t *testing.T) {
	for _, v := range [][]byte{{}, {0}, {4}, {1, 2}, {255}} {
		_, err := parseOverload(v)
		require.Error(t, err, "value %v must be invalid", v)
	}
	for _, v := range [][]byte{{1}, {2}, {3}} {
		got, err := parseOverload(v)
		require.NoError(t, err)
		require.Equal(t, v[0], got)
	}
}

func TestNormalPacketFieldsUnchanged(t *testing.T) {
	pkts := loadCaptures(t)
	d, err := FromBytes(pkts["relay-ack.hex"])
	require.NoError(t, err)
	require.Equal(t, "dhcp-a", d.ServerHostName)
	require.Equal(t, "", d.BootFileName)
	require.Equal(t, MessageTypeAck, d.MessageType())
	require.True(t, bytes.Equal(d.GetOneOption(OptionSubnetMask), []byte{255, 255, 255, 0}))
	require.Equal(t, "lab.example.net", d.DomainName())
}
