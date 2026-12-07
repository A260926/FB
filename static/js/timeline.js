/*
 * Transaction timeline controls.
 *
 * The timeline lets the user try out a sequence of SQL statements inside a
 * single transaction: every successful statement becomes a node anchored
 * with a database savepoint, nodes can be rolled back to, and the whole
 * transaction can be committed or rolled back at the end.
 *
 * Every response carries the timeline identity and a generation counter.
 * Responses from an older timeline or an older generation (for example a
 * slow step finishing after a rollback) are discarded so they never
 * overwrite the current timeline and results.
 */

var timelineState = {
  id:         null,
  status:     "none",
  generation: 0,
  current:    0,
  busy:       false,
  exec_id:    0,
  steps:      []
};

function timelineReset() {
  timelineState = {
    id:         null,
    status:     "none",
    generation: 0,
    current:    0,
    busy:       false,
    exec_id:    0,
    steps:      []
  };
  renderTimeline();
}

// Apply a timeline state coming from the server. Returns false when the
// state is stale and must not touch the page.
function timelineApply(state, allowNew) {
  if (!state || !state.id) return false;

  if (!allowNew && timelineState.id) {
    if (state.id != timelineState.id) return false;
    if (state.generation < timelineState.generation) return false;
  }

  // With no local timeline (e.g. after a disconnect), only adopt a state
  // that is still open; late responses for dead timelines are ignored.
  if (!allowNew && !timelineState.id && state.status != "active") return false;

  timelineState = state;
  renderTimeline();
  return true;
}

// Unpack a response: timeline operations return the state directly, while
// conflict (busy/stale) responses carry it under "timeline".
function timelineUnpack(data) {
  if (data && data.timeline) return data.timeline;
  return data;
}

function timelineRequest(method, path, params, cb) {
  params = params || {};
  if (timelineState.id) params.timeline_id = timelineState.id;

  apiCall(method, path, params, function(data) {
    var state = timelineUnpack(data);
    if (!timelineApply(state, false)) return;
    if (cb) cb(data, state);
  });
}

function beginTimeline() {
  apiCall("post", "/timeline/begin", {}, function(data) {
    var state = timelineUnpack(data);

    // A begin response establishes a brand new timeline identity.
    if (state && state.id) {
      timelineState = state;
      renderTimeline();
    }

    if (data.error) showErrorBanner(data.error);
  });
}

function runTimelineStep() {
  var query = getEditorSelection();
  if (query.length == 0) return;

  setCurrentTab("table_query");
  showQueryProgressMessage();
  timelineState.busy = true;
  updateTimelineControls();

  apiCall("post", "/timeline/exec", { timeline_id: timelineState.id, query: query }, function(data) {
    hideQueryProgressMessage();

    var state = timelineUnpack(data);
    if (!timelineApply(state, false)) return; // stale response, keep current view

    $("#input").show();
    $("#body").removeClass("full");
    $("#results").data("mode", "query");

    var steps = (state && state.steps) || [];
    var step = steps[steps.length - 1];

    if (step) {
      if (step.result) {
        buildTable(step.result);
      } else if (step.error) {
        buildTable({ error: step.error, columns: [], rows: [] });
      }
    }

    if (data.error) showErrorBanner(data.error);
    if (query.match(/(create|drop)\s/i)) loadSchemas();
  });
}

function stopTimelineStep() {
  // Fetch the current execution identity first: a stop request is only
  // valid for the execution that is running right now.
  apiCall("get", "/timeline", {}, function(data) {
    var state = timelineUnpack(data);
    if (!state || !state.id || state.id != timelineState.id || !state.busy) {
      timelineApply(state, false);
      return;
    }

    apiCall("post", "/timeline/stop", { timeline_id: state.id, exec_id: state.exec_id }, function(resp) {
      var st = timelineUnpack(resp);
      if (!timelineApply(st, false)) return;
      if (resp.error) showErrorBanner(resp.error);
    });
  });
}

function rollbackTimelineTo(step) {
  if (!confirm("Roll back to step " + step + "? Later steps will be discarded.")) return;

  timelineRequest("post", "/timeline/rollback", { step: step }, function(data) {
    if (data.error) showErrorBanner(data.error);
  });
}

function commitTimeline() {
  if (!confirm("Commit all kept steps to the database?")) return;

  timelineRequest("post", "/timeline/commit", {}, function(data, state) {
    if (data.error) showErrorBanner(data.error);
    if (state && state.status == "committed") loadSchemas();
  });
}

function abortTimeline() {
  if (!confirm("Roll back the whole transaction? All steps will be lost.")) return;

  timelineRequest("post", "/timeline/abort", {}, function(data) {
    if (data.error) showErrorBanner(data.error);
  });
}

function timelineStepSummary(step) {
  if (!step.result || !step.result.stats) return "";
  var stats = step.result.stats;
  return stats.rows_count + " rows in " + stats.query_duration_ms + " ms";
}

function updateTimelineControls() {
  var active = timelineState.id && timelineState.status == "active";
  var busy   = active && timelineState.busy;

  $("#timeline_begin").toggle(!active);
  $("#timeline_run").toggle(active).prop("disabled", busy);
  $("#timeline_commit").toggle(active).prop("disabled", busy);
  $("#timeline_abort").toggle(active).prop("disabled", busy);
  $("#timeline_stop").toggle(active && busy);
}

function renderTimeline() {
  updateTimelineControls();

  var bar = $("#timeline_bar");
  bar.html("");
  bar.toggle(!!timelineState.id);

  if (!timelineState.id) return;

  var label = "transaction";
  switch (timelineState.status) {
    case "committed":   label = "committed"; break;
    case "rolled_back": label = "rolled back"; break;
    case "terminated":  label = "terminated" + (timelineState.reason ? ": " + timelineState.reason : ""); break;
    case "terminating": label = "terminating..."; break;
    default:            label = timelineState.busy ? "running step..." : "transaction open";
  }

  $("<span class='timeline-status'></span>").text(label).appendTo(bar);

  (timelineState.steps || []).forEach(function(step) {
    var el = $("<span class='timeline-node'></span>").addClass("timeline-node-" + step.status);
    var title = step.id == 0 ? "transaction start" : step.sql;
    var summary = timelineStepSummary(step);

    el.text(step.id == 0 ? "begin" : "#" + step.id);
    el.attr("title", summary ? title + "\n" + summary : title);

    if (step.error) el.attr("title", title + "\n" + step.error);

    if (step.result) {
      el.on("click", function() {
        $("#results").data("mode", "query");
        buildTable(step.result);
      });
    }

    // Kept nodes can be used as a rollback target while the timeline runs.
    if (timelineState.status == "active" && !timelineState.busy &&
        step.status == "ok" && step.id <= timelineState.current_step) {
      var rb = $("<i class='fa fa-mail-reply timeline-node-rollback' title='Roll back to this step'></i>");
      rb.on("click", function(e) {
        e.stopPropagation();
        rollbackTimelineTo(step.id);
      });
      el.append(rb);
    }

    bar.append(el);
  });
}

$(document).ready(function() {
  $("#timeline_begin").on("click", function() { beginTimeline(); });
  $("#timeline_run").on("click", function() { runTimelineStep(); });
  $("#timeline_stop").on("click", function() { stopTimelineStep(); });
  $("#timeline_commit").on("click", function() { commitTimeline(); });
  $("#timeline_abort").on("click", function() { abortTimeline(); });

  // Reset the timeline view when the connection is replaced or dropped.
  $("#close_connection").on("click", function() { timelineReset(); });
  $("#connection_form").on("submit", function() { timelineReset(); });
  $("#database_search").change(function() { timelineReset(); });

  // Pick up a timeline that is still open for this session (page reload).
  getConnection(function(resp) {
    if (resp.error) return;
    apiCall("get", "/timeline", {}, function(data) {
      var state = timelineUnpack(data);
      if (state && state.id) {
        timelineState = state;
        renderTimeline();
      }
    });
  });

  renderTimeline();
});
