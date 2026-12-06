// Copyright 2026 The Gorilla WebSocket Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package websocket_test

import (
	"net/http"

	"github.com/gorilla/websocket"
)

// This example shows how to negotiate per message deflate with context
// takeover (RFC 7692). Enabling both EnableCompression and
// EnableContextTakeover lets each direction of a connection retain a sliding
// window of uncompressed data across messages, so repeated data is compressed
// more efficiently. EnableContextTakeover has no effect on its own.
func ExampleUpgrader_EnableContextTakeover() {
	upgrader := websocket.Upgrader{
		EnableCompression:     true,
		EnableContextTakeover: true,
	}

	http.HandleFunc("/stream", func(w http.ResponseWriter, r *http.Request) {
		conn, err := upgrader.Upgrade(w, r, nil)
		if err != nil {
			return
		}
		defer conn.Close()

		// Later messages reference the history of earlier messages. The
		// connection retains up to 32KiB per direction automatically; the
		// application just writes messages as usual.
		for _, chunk := range eventChunks() {
			if err := conn.WriteMessage(websocket.BinaryMessage, chunk); err != nil {
				return
			}
		}
	})

	dialer := websocket.Dialer{
		EnableCompression:     true,
		EnableContextTakeover: true,
	}
	conn, _, err := dialer.Dial("ws://localhost/stream", nil)
	if err != nil {
		return
	}
	defer conn.Close()

	for {
		messageType, payload, err := conn.ReadMessage()
		if err != nil {
			break
		}
		handleEvent(messageType, payload)
	}
}

// eventChunks returns a few large, mostly identical payloads. With context
// takeover the later chunks compress against the earlier ones.
func eventChunks() [][]byte {
	base := make([]byte, 8*1024)
	for i := range base {
		base[i] = byte('a' + i%26)
	}
	return [][]byte{base, base, base}
}

func handleEvent(messageType int, payload []byte) {}
