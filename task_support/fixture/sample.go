package fixture

import (
	"crypto/tls"
	"net"
)

func dialConfig(conn net.Conn) *tls.Conn {
	return tls.Client(conn, &tls.Config{MinVersion: tls.VersionTLS13})
}

func uncheckedConversion(value uint16) uint8 {
	return uint8(value)
}
