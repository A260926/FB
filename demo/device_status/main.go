// Command device_status is a small, dependency-free demo of melody's
// keyed coalescing broadcast for a device-status page.
//
// A simulator publishes a high-rate status frame for every device through
// Melody's optional BroadcastCoalesced entry point, tagged with the business
// key "device:<id>:status". On any given slow WebSocket connection, pending
// frames sharing that key are replaced by the newest value instead of queueing
// a long tail of stale states. A periodic command frame is sent through the
// ordinary Broadcast path: ordinary messages are ordering barriers, so a
// command can never be crossed by a coalesced merge.
//
// Run:
//
//	go run ./demo/device_status -addr :8080
//
// Then open http://localhost:8080 in a browser. The page shows one row per
// device (always the latest state) and an ordered log of command barriers.
//
// The semantic guarantees are covered by the package test suite:
//
//	go test -run 'TestWriteQueue|TestWritePump|TestBroadcastCoalesced|TestPipe' -v
package main

import (
	"encoding/json"
	"flag"
	"fmt"
	"log"
	"math/rand"
	"net/http"
	"sync/atomic"
	"time"

	"github.com/olahol/melody"
)

const dashboardHTML = `<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>设备状态 · Melody 合并广播演示</title>
<style>
  :root { color-scheme: light dark; }
  body { font-family: -apple-system, "Segoe UI", Roboto, "PingFang SC", sans-serif; margin: 0; background: #0f172a; color: #e2e8f0; }
  header { padding: 18px 24px; background: #1e293b; border-bottom: 1px solid #334155; }
  h1 { margin: 0 0 4px; font-size: 18px; }
  p { margin: 0; color: #94a3b8; font-size: 13px; }
  main { padding: 24px; display: grid; grid-template-columns: 1fr 360px; gap: 24px; }
  @media (max-width: 900px) { main { grid-template-columns: 1fr; } }
  table { width: 100%; border-collapse: collapse; background: #1e293b; border-radius: 10px; overflow: hidden; }
  th, td { padding: 10px 14px; text-align: left; font-size: 14px; border-bottom: 1px solid #334155; }
  th { background: #0f172a; color: #94a3b8; font-weight: 600; }
  .dot { display: inline-block; width: 9px; height: 9px; border-radius: 50%; margin-right: 8px; }
  .online { background: #22c55e; box-shadow: 0 0 8px #22c55e; }
  .card { background: #1e293b; border-radius: 10px; padding: 16px; }
  .card h2 { font-size: 14px; margin: 0 0 12px; color: #cbd5e1; }
  #commands { list-style: none; margin: 0; padding: 0; max-height: 420px; overflow-y: auto; font-size: 13px; }
  #commands li { padding: 8px 10px; border-bottom: 1px solid #334155; font-family: ui-monospace, Menlo, monospace; }
  .barrier { color: #fbbf24; }
  #stats { margin-top: 12px; font-size: 12px; color: #64748b; }
  .ok { color: #22c55e; }
  .err { color: #f87171; }
</style>
</head>
<body>
<header>
  <h1>设备状态页面 · Melody 同键合并广播</h1>
  <p>高频状态使用 <code>BroadcastCoalesced("device:&lt;id&gt;:status", ...)</code>；命令走普通 <code>Broadcast</code> 作为有序屏障。慢连接队列中同键的未写消息只保留最新值。</p>
</header>
<main>
  <section>
    <table>
      <thead><tr><th>设备</th><th>序号</th><th>温度</th><th>CPU</th><th>更新时间</th></tr></thead>
      <tbody id="devices"></tbody>
    </table>
    <div id="stats">连接状态：<span id="conn" class="err">未连接</span> · 收到状态帧 <span id="statusCount">0</span></div>
  </section>
  <aside class="card">
    <h2>命令屏障（普通消息，不参与合并）</h2>
    <ul id="commands"></ul>
  </aside>
</main>
<script>
const tbody = document.getElementById('devices');
const cmdList = document.getElementById('commands');
const connEl = document.getElementById('conn');
const statusCountEl = document.getElementById('statusCount');
const rows = {};
let statusFrames = 0;

function ensureRow(id) {
  if (rows[id]) return rows[id];
  const tr = document.createElement('tr');
  tr.innerHTML = '<td><span class="dot online"></span>' + id + '</td><td data-k="seq"></td><td data-k="temp"></td><td data-k="cpu"></td><td data-k="ts"></td>';
  tbody.appendChild(tr);
  rows[id] = tr;
  return tr;
}

function addCommand(text) {
  const li = document.createElement('li');
  li.className = 'barrier';
  li.textContent = '[' + new Date().toLocaleTimeString() + '] ' + text;
  cmdList.prepend(li);
  while (cmdList.children.length > 50) cmdList.lastChild.remove();
}

function connect() {
  const proto = location.protocol === 'https:' ? 'wss' : 'ws';
  const ws = new WebSocket(proto + '://' + location.host + '/ws');
  ws.onopen = () => { connEl.textContent = '已连接'; connEl.className = 'ok'; };
  ws.onclose = () => { connEl.textContent = '已断开，1s 后重连'; connEl.className = 'err'; setTimeout(connect, 1000); };
  ws.onerror = () => ws.close();
  ws.onmessage = (ev) => {
    let msg;
    try { msg = JSON.parse(ev.data); } catch { return; }
    if (msg.type === 'status') {
      statusFrames++;
      statusCountEl.textContent = statusFrames;
      const tr = ensureRow(msg.device);
      tr.querySelector('[data-k=seq]').textContent = msg.seq;
      tr.querySelector('[data-k=temp]').textContent = msg.temp + ' °C';
      tr.querySelector('[data-k=cpu]').textContent = msg.cpu + ' %';
      tr.querySelector('[data-k=ts]').textContent = new Date(msg.ts).toLocaleTimeString();
    } else if (msg.type === 'command') {
      addCommand('命令 ' + msg.cmd + ' @seq ' + msg.seq);
    }
  };
}
connect();
</script>
</body>
</html>`

// statusFrame is the replaceable device state payload.
type statusFrame struct {
	Type   string  `json:"type"`
	Device string  `json:"device"`
	Seq    int64   `json:"seq"`
	Temp   float64 `json:"temp"`
	CPU    float64 `json:"cpu"`
	TS     int64   `json:"ts"`
}

type commandFrame struct {
	Type string `json:"type"`
	Cmd  string `json:"cmd"`
	Seq  int64  `json:"seq"`
	TS   int64  `json:"ts"`
}

func main() {
	addr := flag.String("addr", ":8080", "HTTP listen address")
	devices := flag.Int("devices", 3, "number of simulated devices")
	rate := flag.Duration("rate", 25*time.Millisecond, "status publish interval per device")
	flag.Parse()

	m := melody.New()
	// Keep the per-connection queue bounded; coalescing keeps same-key state
	// to one waiting slot even under a sustained slow reader.
	m.Config.MessageBufferSize = 64
	m.Config.WriteWait = 5 * time.Second

	var sentFrames atomic.Int64
	var bufferFull atomic.Int64

	m.HandleConnect(func(s *melody.Session) {
		log.Printf("connect: %s (total=%d)", s.RemoteAddr(), m.Len())
	})
	m.HandleDisconnect(func(s *melody.Session) {
		log.Printf("disconnect: %s (total=%d)", s.RemoteAddr(), m.Len())
	})
	m.HandleSentMessage(func(_ *melody.Session, _ []byte) {
		sentFrames.Add(1)
	})
	m.HandleError(func(s *melody.Session, err error) {
		if err == melody.ErrMessageBufferFull {
			bufferFull.Add(1)
			log.Printf("session %s queue full (new slot rejected; same-key replacement still coalesces)", s.RemoteAddr())
			return
		}
		log.Printf("session %s error: %v", s.RemoteAddr(), err)
	})

	http.HandleFunc("/", func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path != "/" {
			http.NotFound(w, r)
			return
		}
		w.Header().Set("Content-Type", "text/html; charset=utf-8")
		_, _ = w.Write([]byte(dashboardHTML))
	})
	http.HandleFunc("/ws", func(w http.ResponseWriter, r *http.Request) {
		_ = m.HandleRequest(w, r)
	})

	go simulate(m, *devices, *rate)

	go func() {
		ticker := time.NewTicker(5 * time.Second)
		defer ticker.Stop()
		for range ticker.C {
			log.Printf("stats: connections=%d sent_frames=%d buffer_full=%d", m.Len(), sentFrames.Load(), bufferFull.Load())
		}
	}()

	log.Printf("device-status demo listening on http://%s (devices=%d, rate=%s)", *addr, *devices, *rate)
	server := &http.Server{Addr: *addr}
	if err := server.ListenAndServe(); err != nil && err != http.ErrServerClosed {
		log.Fatal(err)
	}
}

// simulate publishes coalesced device statuses and periodic command barriers.
func simulate(m *melody.Melody, deviceCount int, rate time.Duration) {
	rng := rand.New(rand.NewSource(time.Now().UnixNano()))
	ids := make([]string, deviceCount)
	for i := range ids {
		ids[i] = fmtDeviceID(i)
	}

	statusTicker := time.NewTicker(rate)
	defer statusTicker.Stop()

	commandTicker := time.NewTicker(2 * time.Second)
	defer commandTicker.Stop()

	var seq atomic.Int64
	var cmdSeq atomic.Int64

	for {
		select {
		case <-statusTicker.C:
			now := time.Now().UnixMilli()
			for _, id := range ids {
				n := seq.Add(1)
				frame := statusFrame{
					Type:   "status",
					Device: id,
					Seq:    n,
					Temp:   20 + rng.Float64()*15,
					CPU:    rng.Float64() * 100,
					TS:     now,
				}
				payload, err := json.Marshal(frame)
				if err != nil {
					log.Printf("marshal status: %v", err)
					continue
				}
				// Business key is per device: all updates for one device merge
				// to the newest waiting value on each connection.
				key := "device:" + id + ":status"
				if err := m.BroadcastCoalesced(key, payload); err != nil {
					log.Printf("broadcast coalesced status: %v", err)
					return
				}
			}
		case <-commandTicker.C:
			frame := commandFrame{
				Type: "command",
				Cmd:  "sync-state",
				Seq:  cmdSeq.Add(1),
				TS:   time.Now().UnixMilli(),
			}
			payload, err := json.Marshal(frame)
			if err != nil {
				log.Printf("marshal command: %v", err)
				continue
			}
			// Ordinary broadcast = ordering barrier. Queued device states on
			// either side of this frame keep their relative order and no
			// coalescing spans across it.
			if err := m.Broadcast(payload); err != nil {
				log.Printf("broadcast command: %v", err)
				return
			}
		}
	}
}

func fmtDeviceID(i int) string {
	return "dev-" + string(rune('a'+i%26)) + fmt.Sprintf("-%02d", i+1)
}
