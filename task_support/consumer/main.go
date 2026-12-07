// Independent production caller. This intentionally needs the new Session API.
package main

import (
	"encoding/json"
	"example.com/workbench/internal/session"
	"example.com/workbench/internal/web"
	"fmt"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"syscall"
	"time"
)

var checks int

func check(ok bool, msg string) {
	checks++
	if !ok {
		panic(msg)
	}
}
func await(s *session.Session, description string, p func(session.Snapshot) bool) session.Snapshot {
	end := time.Now().Add(5 * time.Second)
	for time.Now().Before(end) {
		v := s.Snapshot()
		if p(v) {
			checks++
			return v
		}
		time.Sleep(5 * time.Millisecond)
	}
	panic(fmt.Sprintf("%s timeout: %+v", description, s.Snapshot()))
}
func job(p session.Snapshot, id string) session.Job {
	for _, j := range p.Jobs {
		if j.ID == id {
			return j
		}
	}
	return session.Job{}
}
func all(j session.Job, state string, sig int) bool {
	if len(j.Members) == 0 {
		return false
	}
	for _, m := range j.Members {
		if m.State != state {
			return false
		}
		if state == "stopped" && m.StopSignal != sig {
			return false
		}
		if state == "exited" && m.Signal != sig {
			return false
		}
	}
	return true
}
func must(err error) {
	if err != nil {
		panic(err)
	}
}
func main() {
	root, err := filepath.Abs(".")
	must(err)
	s, err := session.Open(root+"/build/workbench", root+"/build/actor")
	must(err)
	defer s.Close()
	initial := await(s, "broker ready", func(p session.Snapshot) bool { return p.BrokerPID > 0 && p.ForegroundPGID == p.BrokerPID })
	keeper, err := s.StartJob([]string{"worker"}, true)
	must(err)
	await(s, "keeper foreground", func(p session.Snapshot) bool {
		j := job(p, keeper)
		return all(j, "running", 0) && p.ForegroundPGID == j.PGID
	})
	h := web.Handler(s)
	w := httptest.NewRecorder()
	h.ServeHTTP(w, httptest.NewRequest("POST", "/api/jobs", strings.NewReader(`{"roles":["reader","worker"],"foreground":false}`)))
	check(w.Code == 201, "HTTP start status")
	var response struct {
		ID string `json:"id"`
	}
	must(json.Unmarshal(w.Body.Bytes(), &response))
	id := response.ID
	check(id != "" && id != keeper, "opaque independent job ID")
	stopped := await(s, "real background SIGTTIN", func(p session.Snapshot) bool {
		j := job(p, id)
		return j.State == "stopped" && all(j, "stopped", int(syscall.SIGTTIN))
	})
	j := job(stopped, id)
	check(len(j.Members) == 2 && j.PGID == j.Members[0].PID, "two-member group leader")
	check(stopped.ForegroundPGID == job(stopped, keeper).PGID, "background did not steal terminal")
	for _, m := range j.Members {
		g, e := syscall.Getpgid(m.PID)
		must(e)
		check(g == j.PGID, "kernel group mismatch")
	}
	foreground := func(id string) {
		w := httptest.NewRecorder()
		h.ServeHTTP(w, httptest.NewRequest("POST", "/api/jobs/"+id+"/foreground", nil))
		check(w.Code == 204, "HTTP foreground failed")
	}
	foreground(id)
	await(s, "foreground continued", func(p session.Snapshot) bool {
		j := job(p, id)
		return all(j, "running", 0) && p.ForegroundPGID == j.PGID
	})
	must(s.Input("status\n"))
	await(s, "reader consumed terminal", func(p session.Snapshot) bool { return strings.Contains(p.Output, "READ role=reader") })
	must(s.Input(string([]byte{26})))
	await(s, "terminal Ctrl-Z all members", func(p session.Snapshot) bool {
		j := job(p, id)
		return all(j, "stopped", int(syscall.SIGTSTP)) && p.ForegroundPGID == initial.BrokerPID
	})
	must(s.Background(id))
	await(s, "background resumed reader stops again", func(p session.Snapshot) bool { return all(job(p, id), "stopped", int(syscall.SIGTTIN)) })
	must(s.Foreground(id))
	await(s, "second foreground", func(p session.Snapshot) bool {
		return all(job(p, id), "running", 0) && p.ForegroundPGID == job(p, id).PGID
	})
	must(s.Input(string([]byte{3})))
	await(s, "terminal Ctrl-C all members", func(p session.Snapshot) bool {
		return all(job(p, id), "exited", int(syscall.SIGINT)) && p.ForegroundPGID == initial.BrokerPID
	})
	check(s.Foreground(id) != nil, "exited foreground accepted")
	check(s.Background("unknown") != nil, "unknown background accepted")
	check(job(s.Snapshot(), keeper).State == "running", "stale action harmed keeper")
	partial, err := s.StartJob([]string{"selfstop", "worker"}, true)
	must(err)
	await(s, "partial member stop", func(p session.Snapshot) bool {
		j := job(p, partial)
		return len(j.Members) == 2 && j.Members[0].State == "stopped" && j.Members[0].StopSignal == int(syscall.SIGSTOP) && j.Members[1].State == "running" && j.State == "running" && p.ForegroundPGID == j.PGID
	})
	must(s.Suspend(partial))
	await(s, "suspend entire partial group", func(p session.Snapshot) bool {
		return all(job(p, partial), "stopped", int(syscall.SIGSTOP)) && p.ForegroundPGID == initial.BrokerPID
	})
	must(s.Foreground(partial))
	await(s, "partial group resumed", func(p session.Snapshot) bool { return all(job(p, partial), "running", 0) })
	must(s.Input("exit 4\n"))
	await(s, "leader exited worker alive", func(p session.Snapshot) bool {
		j := job(p, partial)
		return len(j.Members) == 2 && j.Members[0].State == "exited" && j.Members[0].ExitCode == 4 && j.Members[1].State == "running" && j.State == "running" && p.ForegroundPGID == j.PGID
	})
	must(s.Input(string([]byte{3})))
	await(s, "remaining worker signaled", func(p session.Snapshot) bool {
		return job(p, partial).State == "exited" && p.ForegroundPGID == initial.BrokerPID
	})
	must(s.Suspend(keeper))
	final := await(s, "keeper stopped before close", func(p session.Snapshot) bool { return all(job(p, keeper), "stopped", int(syscall.SIGSTOP)) })
	must(s.Close())
	must(s.Close())
	check(s.Snapshot().Closed, "close not observable")
	for _, j := range final.Jobs {
		for _, m := range j.Members {
			check(syscall.Kill(m.PID, 0) == syscall.ESRCH, "owned member remains after close")
		}
	}
	_, err = s.StartJob([]string{"worker"}, false)
	check(err != nil, "closed start accepted")
	fmt.Printf("KERNEL_JOBCONTROL checks=%d jobs=3 ttin=true tstp=true int=true partial=true reaped=true\n", checks)
	_ = os.Stdout
}
