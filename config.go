package melody

import "time"

// Config melody configuration struct.
type Config struct {
	WriteWait                 time.Duration // Duration until write times out.
	PongWait                  time.Duration // Timeout for waiting on pong.
	PingPeriod                time.Duration // Duration between pings.
	MaxMessageSize            int64         // Maximum size in bytes of a message.
	MessageBufferSize         int           // The max amount of messages that can be waiting in a sessions queue before new (non-replacing) enqueues are rejected with ErrMessageBufferFull. Keyed coalesced replacements reuse an existing slot and never consume capacity; close frames are always enqueued.
	ConcurrentMessageHandling bool          // Handle messages from sessions concurrently.
}

func newConfig() *Config {
	return &Config{
		WriteWait:         10 * time.Second,
		PongWait:          60 * time.Second,
		PingPeriod:        54 * time.Second,
		MaxMessageSize:    512,
		MessageBufferSize: 256,
	}
}
