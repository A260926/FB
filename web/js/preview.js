// Step-by-step route preview.  Uses requestAnimationFrame to move a token
// along the geometric route so the coach can walk a route leg by leg, or an
// entire team through all its legs.

export function createPreviewController(state) {
  let raf = 0;
  let playing = false;

  function stop() {
    playing = false;
    cancelAnimationFrame(raf);
    raf = 0;
    state.preview = null;
    state.renderCanvas();
    renderReadout(state, null);
    clearPlaybackHighlight();
  }

  function chooseLeg(teamNo, legNo) {
    const plan = currentPlan(state);
    if (!plan) return null;
    const team = plan.teams.find((t) => t.team === teamNo);
    if (!team) return null;
    return team.legs.find((l) => l.leg === legNo) || null;
  }

  function playLeg(teamNo, legNo) {
    stop();
    const leg = chooseLeg(teamNo, legNo);
    if (!leg) {
      state.notify('当前没有可预演的求解结果', 'bad');
      return;
    }
    playSegments([{ teamNo, leg, label: `队${teamNo} 第${legNo}棒` }]);
  }

  function playTeam(teamNo) {
    stop();
    const plan = currentPlan(state);
    if (!plan) {
      state.notify('当前没有可预演的求解结果', 'bad');
      return;
    }
    const team = plan.teams.find((t) => t.team === teamNo);
    if (!team) return;
    const segments = team.legs.map((leg) => ({ teamNo, leg, label: `队${teamNo} 第${leg.leg}棒` }));
    playSegments(segments);
  }

  function playSegments(segments) {
    const course = state.scenario.course;
    const legByNumber = new Map(course.legs.map((l) => [l.number, l]));
    const geoms = state.geoms;
    // One timeline entry per traversed segment, plus a short rest marker at
    // the end of every leg.
    const timeline = [];
    for (const seg of segments) {
      const leg = legByNumber.get(seg.leg.leg);
      if (!leg) continue;
      for (const step of seg.leg.steps) {
        const g = geoms.get(step.edgeId);
        if (!g) continue;
        timeline.push({ step, g, seg, leg });
      }
      timeline.push({ rest: true, seg, leg });
    }
    if (!timeline.length) return;

    const durationPerEdge = 900;
    const restDuration = 700;
    const startTime = performance.now();
    playing = true;
    renderTimeline(state, segments);
    const readout = document.getElementById('preview-readout');
    readout.innerHTML = '';
    const summary = document.createElement('div');
    summary.className = 'micro';
    summary.textContent = `${segments.length} 棒 · ${timeline.filter((x) => !x.rest).length} 段 · 播放中`;
    readout.appendChild(summary);

    const totalDuration = timeline.reduce((a, it) => a + (it.rest ? restDuration : durationPerEdge), 0);
    const stateAt = (elapsed) => {
      let i = 0;
      while (i < timeline.length) {
        const item = timeline[i];
        const dur = item.rest ? restDuration : durationPerEdge;
        if (elapsed < dur) return { item, local: elapsed / dur };
        elapsed -= dur;
        i++;
      }
      return { item: timeline[timeline.length - 1], local: 1 };
    };

    const tick = () => {
      if (!playing) return;
      const elapsed = performance.now() - startTime;
      if (elapsed >= totalDuration) {
        stop();
        state.notify('预演结束', 'good');
        return;
      }
      const { item, local } = stateAt(elapsed);
      highlightStep(item);
      if (item.rest) {
        const last = timeline[Math.max(0, timeline.indexOf(item) - 1)];
        const p = last && last.g ? last.g.pointAt(last.step.direction === 'reverse' ? 0 : 1) : { x: 500, y: 320 };
        state.preview = { pathPoints: p, label: item.seg.label };
      } else {
        const t = item.step.direction === 'reverse' ? 1 - local : local;
        const p = item.g.pointAt(t);
        state.preview = { pathPoints: p, label: `${item.seg.label} · ${item.step.edgeId}` };
        updateBar(item, local);
      }
      state.renderCanvas();
      raf = requestAnimationFrame(tick);
    };
    raf = requestAnimationFrame(tick);
  }

  function highlightStep(item) {
    const host = document.getElementById('preview-steps');
    const key = item.rest ? null : `${item.seg.teamNo}-${item.seg.leg.leg}-${item.step.edgeId}-${item.step.direction}`;
    for (const node of host.querySelectorAll('.preview-step')) {
      node.classList.toggle('active', node.dataset.key === key);
    }
  }

  function updateBar(item, local) {
    const key = `${item.seg.teamNo}-${item.seg.leg.leg}-${item.step.edgeId}-${item.step.direction}`;
    const bar = document.querySelector(`.preview-step[data-key="${key}"] .bar > i`);
    if (bar) bar.style.width = `${Math.round(local * 100)}%`;
  }

  function clearPlaybackHighlight() {
    const host = document.getElementById('preview-steps');
    if (!host) return;
    for (const node of host.querySelectorAll('.preview-step')) {
      node.classList.remove('active');
      const bar = node.querySelector('.bar > i');
      if (bar) bar.style.width = '0';
    }
  }

  function renderReadout(state, seg) {
    const host = document.getElementById('preview-readout');
    host.innerHTML = '';
    if (!seg) {
      const p = document.createElement('p');
      p.className = 'empty';
      p.textContent = '选择队伍与棒次，然后播放。预演使用求解结果中的实际路线。';
      host.appendChild(p);
    }
  }

  return { playLeg, playTeam, stop };
}

export function currentPlan(state) {
  if (state.solveResult && (state.solveResult.status === 'fair' || state.solveResult.status === 'unsat') && state.solveResult.teams && state.solveResult.teams.length) {
    return { teams: state.solveResult.teams, label: '求解结果' };
  }
  if (state.solveResult && state.solveResult.reference) {
    return { teams: state.solveResult.reference.teams, label: '参考组合（非求解结果，仅解释失衡）' };
  }
  return null;
}

// renderTimeline shows the ordered steps of the current playback as a
// clickable/inspectable list.
export function renderTimeline(state, segments) {
  const host = document.getElementById('preview-steps');
  host.innerHTML = '';
  for (const seg of segments) {
    const legCard = document.createElement('div');
    legCard.className = 'team-card';
    const head = document.createElement('h5');
    head.textContent = seg.label;
    legCard.appendChild(head);
    const meta = document.createElement('div');
    meta.className = 'micro';
    meta.textContent = `${seg.leg.routeId} · ${seg.leg.length.toFixed(1)} m · ${seg.leg.steps.length} 段`;
    legCard.appendChild(meta);
    for (const step of seg.leg.steps) {
      const row = document.createElement('div');
      row.className = 'preview-step';
      row.dataset.key = `${seg.teamNo}-${seg.leg.leg}-${step.edgeId}-${step.direction}`;
      const id = document.createElement('span');
      id.textContent = `${step.edgeId} ${step.from}→${step.to}`;
      const dir = document.createElement('span');
      dir.className = 'dir' + (step.direction === 'reverse' ? ' r' : '');
      dir.textContent = step.direction === 'reverse' ? '反向' : '顺向';
      const bar = document.createElement('span');
      bar.className = 'bar';
      const fill = document.createElement('i');
      bar.appendChild(fill);
      const len = document.createElement('span');
      len.className = 'len';
      len.textContent = `${step.length.toFixed(1)} m`;
      row.appendChild(id); row.appendChild(dir); row.appendChild(bar); row.appendChild(len);
      legCard.appendChild(row);
    }
    host.appendChild(legCard);
  }
}

// renderTeamOverview shows all teams' legs from the current result.
export function renderTeamOverview(state) {
  const host = document.getElementById('preview-teams');
  if (!host) return;
  host.innerHTML = '';
  const plan = currentPlan(state);
  if (!plan) {
    const p = document.createElement('div');
    p.className = 'empty';
    p.textContent = '尚无结果可预演。先到“求解”页求解，或加载示例。';
    host.appendChild(p);
    return;
  }
  const caption = document.createElement('div');
  caption.className = 'micro';
  caption.style.marginBottom = '.4rem';
  caption.textContent = `数据来源：${plan.label}`;
  host.appendChild(caption);
  for (const team of plan.teams) {
    const card = document.createElement('div');
    card.className = 'team-card';
    const head = document.createElement('div');
    head.className = 'micro';
    head.textContent = `队${team.team} · 总距离 ${team.totalLength.toFixed(1)} m`;
    head.style.fontWeight = '700';
    card.appendChild(head);
    for (const leg of team.legs) {
      const row = document.createElement('div');
      row.className = 'leg-row';
      const no = document.createElement('span');
      no.textContent = `第${leg.leg}棒`;
      no.style.fontWeight = '600';
      const route = document.createElement('span');
      route.className = 'muted';
      route.textContent = leg.routeId;
      route.style.fontFamily = 'var(--mono)';
      const len = document.createElement('span');
      len.textContent = `${leg.length.toFixed(1)} m`;
      row.appendChild(no); row.appendChild(route); row.appendChild(len);
      card.appendChild(row);
    }
    host.appendChild(card);
  }
}
