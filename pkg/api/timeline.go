package api

import (
	"errors"
	"strconv"
	"sync"

	"github.com/gin-gonic/gin"

	"github.com/sosedoff/pgweb/pkg/client"
	"github.com/sosedoff/pgweb/pkg/command"
)

var (
	// DbTimelines tracks the active transaction timeline per session
	DbTimelines = NewTimelineManager()

	errTimelineActive = errors.New("an active transaction timeline already exists")
	errNoTimeline     = errors.New("no active transaction timeline")
	errTimelineStale  = errors.New("timeline id does not match the current timeline")
)

// TimelineManager keeps one transaction timeline per session key.
type TimelineManager struct {
	mu        sync.Mutex
	timelines map[string]*client.Timeline
}

// NewTimelineManager creates an empty timeline registry.
func NewTimelineManager() *TimelineManager {
	return &TimelineManager{
		timelines: map[string]*client.Timeline{},
	}
}

// Get returns the timeline for the session key, or nil.
func (m *TimelineManager) Get(key string) *client.Timeline {
	m.mu.Lock()
	defer m.mu.Unlock()
	return m.timelines[key]
}

// Begin starts a new timeline for the session key. A previously closed
// timeline is replaced; an active one is kept and reported as an error.
func (m *TimelineManager) Begin(key string, cl *client.Client) (*client.Timeline, error) {
	m.mu.Lock()
	defer m.mu.Unlock()

	if old := m.timelines[key]; old != nil && old.IsActive() {
		return nil, errTimelineActive
	}

	tl, err := client.NewTimeline(cl)
	if err != nil {
		return nil, err
	}

	m.timelines[key] = tl
	return tl, nil
}

// Terminate tears down the timeline for the session key, cancelling any
// running step and rolling back the uncommitted transaction. When remove
// is set the timeline is also dropped from the registry.
func (m *TimelineManager) Terminate(key string, reason string, remove bool) {
	m.mu.Lock()
	tl := m.timelines[key]
	if remove {
		delete(m.timelines, key)
	}
	m.mu.Unlock()

	if tl != nil {
		tl.Terminate(reason)
	}
}

// timelineKey returns the registry key for the request: the session id in
// multi-session mode, or a fixed key for the single shared connection.
func timelineKey(c *gin.Context) string {
	if command.Opts.Sessions {
		return getSessionId(c.Request)
	}
	return ""
}

// requireTimeline resolves the timeline for the request and verifies the
// timeline identity supplied by the client.
func requireTimeline(c *gin.Context) *client.Timeline {
	tl := DbTimelines.Get(timelineKey(c))
	if tl == nil {
		errorResponse(c, 400, errNoTimeline)
		return nil
	}

	id := c.Request.FormValue("timeline_id")
	if id == "" || id != tl.ID() {
		timelineConflict(c, tl.State(), errTimelineStale.Error())
		return nil
	}

	return tl
}

// timelineConflict reports a 409 response carrying the current state so the
// client can resynchronize its view of the timeline.
func timelineConflict(c *gin.Context, state *client.TimelineState, message string) {
	c.JSON(409, gin.H{"status": 409, "error": message, "timeline": state})
}

// serveTimelineError maps timeline errors to HTTP responses.
func serveTimelineError(c *gin.Context, state *client.TimelineState, err error) {
	switch {
	case errors.Is(err, client.ErrTimelineBusy):
		timelineConflict(c, state, err.Error())
	case errors.Is(err, client.ErrTimelineTerminated):
		timelineConflict(c, state, err.Error())
	case errors.Is(err, client.ErrTimelineClosed):
		timelineConflict(c, state, err.Error())
	case errors.Is(err, client.ErrExecutionNotActive):
		timelineConflict(c, state, err.Error())
	default:
		badRequest(c, err)
	}
}

// GetTimeline renders the current transaction timeline state.
func GetTimeline(c *gin.Context) {
	tl := DbTimelines.Get(timelineKey(c))
	if tl == nil {
		successResponse(c, gin.H{"status": "none", "steps": []interface{}{}})
		return
	}

	successResponse(c, tl.State())
}

// BeginTimeline starts a new transaction timeline.
func BeginTimeline(c *gin.Context) {
	tl, err := DbTimelines.Begin(timelineKey(c), DB(c))
	if err != nil {
		if errors.Is(err, errTimelineActive) {
			timelineConflict(c, DbTimelines.Get(timelineKey(c)).State(), err.Error())
			return
		}
		badRequest(c, err)
		return
	}

	successResponse(c, tl.State())
}

// ExecTimelineStep executes one SQL statement as a timeline step.
func ExecTimelineStep(c *gin.Context) {
	tl := requireTimeline(c)
	if tl == nil {
		return
	}

	query := cleanQuery(c.Request.FormValue("query"))
	if query == "" {
		badRequest(c, errQueryRequired)
		return
	}

	state, err := tl.Exec(query)
	if err != nil {
		serveTimelineError(c, state, err)
		return
	}

	successResponse(c, state)
}

// RollbackTimeline rolls the transaction back to the given step.
func RollbackTimeline(c *gin.Context) {
	tl := requireTimeline(c)
	if tl == nil {
		return
	}

	step, err := strconv.Atoi(c.Request.FormValue("step"))
	if err != nil {
		badRequest(c, "step must be a number")
		return
	}

	state, err := tl.RollbackTo(step)
	if err != nil {
		serveTimelineError(c, state, err)
		return
	}

	successResponse(c, state)
}

// CommitTimeline commits the timeline transaction.
func CommitTimeline(c *gin.Context) {
	tl := requireTimeline(c)
	if tl == nil {
		return
	}

	state, err := tl.Commit()
	if err != nil {
		serveTimelineError(c, state, err)
		return
	}

	successResponse(c, state)
}

// AbortTimeline rolls the whole timeline transaction back.
func AbortTimeline(c *gin.Context) {
	tl := requireTimeline(c)
	if tl == nil {
		return
	}

	state, err := tl.Abort()
	if err != nil {
		serveTimelineError(c, state, err)
		return
	}

	successResponse(c, state)
}

// StopTimelineStep cancels the currently running step.
func StopTimelineStep(c *gin.Context) {
	tl := requireTimeline(c)
	if tl == nil {
		return
	}

	execID, err := strconv.ParseUint(c.Request.FormValue("exec_id"), 10, 64)
	if err != nil {
		badRequest(c, "exec_id must be a number")
		return
	}

	state, err := tl.Stop(execID)
	if err != nil {
		serveTimelineError(c, state, err)
		return
	}

	successResponse(c, state)
}
