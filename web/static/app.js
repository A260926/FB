// app.js — 原生 JavaScript，无框架、无外部依赖。
// 负责签表渲染、来源展示、成绩录入、修订预览、阻塞逐场撤销与演示剧本。
(function () {
  'use strict';

  var DEMO_ID = 'demo-13';
  var V = window.BracketView;

  var state = {
    bracket: null,
    selected: null, // {round, index}
    lastPreview: null,
    lastEntry: null
  };

  function $(id) { return document.getElementById(id); }

  function api(path, options) {
    return fetch(path, Object.assign({
      headers: { 'Content-Type': 'application/json' }
    }, options)).then(function (resp) {
      return resp.json().then(function (body) {
        if (!resp.ok) {
          var err = new Error(body.error || ('HTTP ' + resp.status));
          err.code = body.code;
          throw err;
        }
        return body;
      });
    });
  }

  function flash(kind, message) {
    var host = $('match-detail');
    var el = document.createElement('div');
    el.className = 'flash ' + kind;
    el.textContent = message;
    host.prepend(el);
    setTimeout(function () { el.remove(); }, 6000);
  }

  // ---------- 渲染：签表 ----------

  function renderMeta() {
    var b = state.bracket;
    var byes = 0, finished = 0, walkovers = 0, pending = 0;
    b.rounds.forEach(function (round) {
      round.forEach(function (m) {
        if (m.status === 'bye') byes++;
        if (m.status === 'finished') finished++;
        if (m.status === 'walkover') walkovers++;
        if (m.status === 'pending' && !m.auto && (m.slotA || m.slotB)) pending++;
      });
    });
    $('meta-body').innerHTML =
      stat('选手人数', b.players.length) +
      stat('签表容量', b.size + '（最小二次幂）') +
      stat('轮次', b.totalRounds) +
      stat('轮空场', byes) +
      stat('已确认比分', finished) +
      stat('弃权', walkovers) +
      stat('待录入', pending);
  }

  function stat(label, value) {
    return '<div class="stat"><span>' + label + '</span><b>' + value + '</b></div>';
  }

  function renderBracket() {
    var b = state.bracket;
    var root = $('bracket');
    root.innerHTML = '';
    var rounds = document.createElement('div');
    rounds.className = 'rounds';

    b.rounds.forEach(function (round, rIdx) {
      var col = document.createElement('div');
      col.className = 'round';
      var h = document.createElement('h3');
      h.textContent = V.roundName(rIdx + 1, b.totalRounds) + '（' + round.length + ' 场）';
      col.appendChild(h);

      round.forEach(function (m, i) {
        col.appendChild(renderMatch(m, rIdx, i));
      });
      rounds.appendChild(col);
    });
    root.appendChild(rounds);
  }

  function renderMatch(m, rIdx, i) {
    var b = state.bracket;
    var el = document.createElement('div');
    el.className = 'match';
    if (state.selected && state.selected.round === rIdx + 1 && state.selected.index === i) {
      el.classList.add('selected');
    }
    var inconsistent = (b.inconsistency || []).some(function (x) {
      return x.matchId === m.id;
    });
    if (inconsistent) el.classList.add('inconsistent');

    var badge = '<span class="badge ' + m.status + '">' + V.statusLabel(m.status) + '</span>';
    if (inconsistent) badge += ' <span class="badge inconsistent">待处理</span>';

    el.innerHTML =
      '<div class="mid"><span>' + m.id + '</span>' + badge + '</div>' +
      playerRow(m, m.slotA, 0) +
      playerRow(m, m.slotB, 1);

    el.addEventListener('click', function () {
      state.selected = { round: rIdx + 1, index: i };
      hidePreview();
      renderBracket();
      renderDetail();
    });
    return el;
  }

  function playerRow(m, seed, slot) {
    var name = V.playerName(state.bracket, seed);
    var cls = 'player' + (seed ? '' : ' empty') + (m.winner === seed && seed ? ' winner' : '');
    var score = '';
    if (m.status === 'finished') {
      score = '<span class="score">' + (slot === 0 ? m.scoreA : m.scoreB) + '</span>';
    } else if (m.status === 'walkover') {
      score = '<span class="score">' + (m.walkLoser === seed ? '弃权' : '晋级') + '</span>';
    }
    return '<div class="' + cls + '"><span>' + name + '</span>' + score + '</div>';
  }

  // ---------- 渲染：工作台与来源 ----------

  function renderDetail() {
    if (!state.selected) return;
    var b = state.bracket;
    var m = b.rounds[state.selected.round - 1][state.selected.index];
    var host = $('match-detail');
    host.innerHTML = '';

    var h = document.createElement('h3');
    h.textContent = m.id + ' · ' + V.roundName(m.round, b.totalRounds);
    host.appendChild(h);

    var summary = document.createElement('p');
    summary.className = 'hint';
    summary.textContent = V.summarizeMatch(b, m);
    host.appendChild(summary);

    host.appendChild(renderSources(m));

    if (m.auto) {
      var note = document.createElement('div');
      note.className = 'flash info';
      note.textContent = '轮空由签表结构自动生成，教练不能手工录入或撤销；上游槽位变化时系统会自动重算。';
      host.appendChild(note);
      return;
    }
    if (!m.slotA && !m.slotB) {
      var empty = document.createElement('div');
      empty.className = 'flash error';
      empty.textContent = '双空位对阵：两个槽位都没有选手，系统不会凭空生成选手，此场不可录入。';
      host.appendChild(empty);
      return;
    }
    host.appendChild(renderEntryForm(m));
  }

  function renderSources(m) {
    var box = document.createElement('div');
    var title = document.createElement('h4');
    title.textContent = '各轮来源';
    box.appendChild(title);
    var list = document.createElement('ul');
    list.className = 'source-list';
    [0, 1].forEach(function (slot) {
      var s = V.sourceOf(state.bracket, m.round, m.index, slot);
      var li = document.createElement('li');
      li.className = 'kind-' + s.kind;
      li.innerHTML = '<b>' + (slot === 0 ? '左槽位' : '右槽位') + '：</b>' +
        escapeHtml(s.label) + '<br><span class="hint">' + escapeHtml(s.detail) + '</span>';
      list.appendChild(li);
    });
    box.appendChild(list);
    return box;
  }

  function renderEntryForm(m) {
    var b = state.bracket;
    var form = document.createElement('div');
    var nameA = V.playerName(b, m.slotA);
    var nameB = V.playerName(b, m.slotB);
    var isWalk = m.status === 'walkover';
    form.innerHTML =
      '<h4>' + (m.status === 'pending' ? '录入成绩' : '修订成绩（先预览再提交）') + '</h4>' +
      '<div class="form-row"><label>类型</label>' +
        '<label><input type="radio" name="kind" value="score" ' + (isWalk ? '' : 'checked') + '> 比分</label>' +
        '<label><input type="radio" name="kind" value="walk" ' + (isWalk ? 'checked' : '') + '> 弃权</label>' +
      '</div>' +
      '<div class="form-row" id="score-row">' +
        '<span>' + escapeHtml(nameA) + '</span><input type="number" min="0" id="score-a" value="' + (m.status === 'finished' ? m.scoreA : '') + '">' +
        '<span>:</span><input type="number" min="0" id="score-b" value="' + (m.status === 'finished' ? m.scoreB : '') + '">' +
        '<span>' + escapeHtml(nameB) + '</span>' +
      '</div>' +
      '<div class="form-row" id="walk-row" hidden>' +
        '<label>弃权方</label>' +
        '<label><input type="radio" name="loser" value="' + m.slotA + '" ' + (isWalk && m.walkLoser === m.slotA ? 'checked' : '') + '> ' + escapeHtml(nameA) + '</label>' +
        '<label><input type="radio" name="loser" value="' + m.slotB + '" ' + (isWalk && m.walkLoser === m.slotB ? 'checked' : '') + '> ' + escapeHtml(nameB) + '</label>' +
      '</div>' +
      '<div class="btn-group">' +
        '<button type="button" id="btn-preview">预览修订影响</button>' +
        (m.status === 'pending' ? '' : '<button type="button" class="danger" id="btn-revert">撤销本场成绩</button>') +
      '</div>';

    var radios = form.querySelectorAll('input[name="kind"]');
    radios.forEach(function (r) {
      r.addEventListener('change', function () {
        var walk = form.querySelector('input[name="kind"]:checked').value === 'walk';
        form.querySelector('#score-row').hidden = walk;
        form.querySelector('#walk-row').hidden = !walk;
      });
    });

    form.querySelector('#btn-preview').addEventListener('click', function () {
      onPreview(m);
    });
    var revertBtn = form.querySelector('#btn-revert');
    if (revertBtn) {
      revertBtn.addEventListener('click', function () {
        onRevert(m.round, m.index);
      });
    }
    return form;
  }

  function collectEntry(m) {
    var form = document.querySelector('#match-detail');
    var kind = form.querySelector('input[name="kind"]:checked').value;
    if (kind === 'walk') {
      var loser = form.querySelector('input[name="loser"]:checked');
      if (!loser) throw new Error('请选择弃权方');
      return { round: m.round, index: m.index, walkover: true, loserSeed: Number(loser.value) };
    }
    var a = Number(form.querySelector('#score-a').value);
    var bScore = Number(form.querySelector('#score-b').value);
    if (Number.isNaN(a) || Number.isNaN(bScore)) throw new Error('请填写双方比分');
    return { round: m.round, index: m.index, scoreA: a, scoreB: bScore };
  }

  // ---------- 预览与提交 ----------

  function onPreview(m) {
    var entry;
    try { entry = collectEntry(m); } catch (e) { flash('error', e.message); return; }
    state.lastEntry = entry;
    api('/api/brackets/' + DEMO_ID + '/preview', { method: 'POST', body: JSON.stringify(entry) })
      .then(function (preview) {
        state.lastPreview = preview;
        renderPreview(preview);
      })
      .catch(function (err) { flash('error', err.message); });
  }

  function renderPreview(preview) {
    var panel = $('preview-panel');
    var body = $('preview-body');
    panel.hidden = false;
    body.innerHTML = '';

    if (!preview.allowed) {
      var blocked = document.createElement('div');
      blocked.className = 'preview-blocked';
      blocked.innerHTML = '<h3>修订被阻塞：须先逐场撤销下游成绩</h3>' +
        '<p>' + escapeHtml(preview.reason || '存在受影响的已确认对阵') + '</p>' +
        '<p class="hint">系统不会把新选手替进旧比分。请按从下游到上游的顺序，逐场点击“撤销此场”。</p>';
      (preview.blocked || []).forEach(function (bm) {
        var item = document.createElement('div');
        item.className = 'blocked-item';
        var head = document.createElement('div');
        head.innerHTML = '<b>' + bm.id + '</b> · <span class="badge ' + bm.status + '">' +
          V.statusLabel(bm.status) + '</span>';
        var detail = document.createElement('div');
        detail.textContent = bm.detail;
        var btn = document.createElement('button');
        btn.className = 'danger';
        btn.style.marginTop = '.4rem';
        btn.textContent = '撤销此场';
        btn.addEventListener('click', function () {
          onRevert(bm.round, bm.index, true);
        });
        item.appendChild(head);
        item.appendChild(detail);
        item.appendChild(btn);
        blocked.appendChild(item);
      });
      body.appendChild(blocked);
      panel.scrollIntoView({ behavior: 'smooth' });
      return;
    }

    var ok = document.createElement('div');
    ok.className = 'preview-ok';
    ok.innerHTML = '<h3>试算通过：可以提交</h3><p class="hint">下列变化仅为预览，点击“确认提交”后才会写入。</p>';
    var changes = V.diffPreview(preview.before, preview.after);
    if (changes.length === 0) {
      ok.innerHTML += '<p>试算结果与当前签表一致，没有变化。</p>';
    } else {
      var table = document.createElement('table');
      table.className = 'diff-table';
      table.innerHTML = '<tr><th>对阵</th><th>修订前</th><th>修订后</th></tr>';
      changes.forEach(function (c) {
        var tr = document.createElement('tr');
        tr.innerHTML = '<td>' + c.id + '</td><td>' + escapeHtml(c.before) +
          '</td><td>' + escapeHtml(c.after) + '</td>';
        table.appendChild(tr);
      });
      ok.appendChild(table);
    }
    var submit = document.createElement('button');
    submit.style.marginTop = '.75rem';
    submit.textContent = '确认提交';
    submit.addEventListener('click', onSubmit);
    ok.appendChild(submit);
    body.appendChild(ok);
    panel.scrollIntoView({ behavior: 'smooth' });
  }

  function onSubmit() {
    if (!state.lastEntry) return;
    api('/api/brackets/' + DEMO_ID + '/entries', { method: 'POST', body: JSON.stringify(state.lastEntry) })
      .then(function (view) {
        state.bracket = view;
        hidePreview();
        renderAll();
        flash('ok', '成绩已提交，依赖链已重新计算。');
      })
      .catch(function (err) {
        flash('error', '提交被拒绝：' + err.message);
        if (err.code === 'blocked') {
          var m = state.selected;
          if (m) api('/api/brackets/' + DEMO_ID + '/preview',
            { method: 'POST', body: JSON.stringify(state.lastEntry) })
            .then(renderPreview).catch(function () {});
        }
      });
  }

  function onRevert(round, index, keepPreview) {
    if (!keepPreview && !window.confirm('确认撤销 ' + 'r' + round + 'm' + index + ' 的成绩？该场将回到未录入状态。')) {
      return;
    }
    api('/api/brackets/' + DEMO_ID + '/revert', {
      method: 'POST',
      body: JSON.stringify({ round: round, index: index })
    }).then(function (view) {
      state.bracket = view;
      renderAll();
      flash('ok', 'r' + round + 'm' + index + ' 已撤销，依赖已重新计算。');
      if (keepPreview && state.lastEntry) {
        api('/api/brackets/' + DEMO_ID + '/preview',
          { method: 'POST', body: JSON.stringify(state.lastEntry) })
          .then(renderPreview).catch(function () {});
      } else {
        hidePreview();
      }
    }).catch(function (err) { flash('error', err.message); });
  }

  function hidePreview() {
    $('preview-panel').hidden = true;
    state.lastPreview = null;
  }

  // ---------- 演示剧本与重置 ----------

  function loadTranscript() {
    api('/api/demo/transcript').then(function (tr) {
      var panel = $('transcript-panel');
      var body = $('transcript-body');
      panel.hidden = false;
      body.innerHTML =
        '<p class="hint">' + tr.title + ' · 签表容量 ' + tr.bracketSize +
        ' · 共 ' + tr.steps.length + ' 个固定步骤</p>';
      tr.steps.forEach(function (s) {
        var div = document.createElement('div');
        div.className = 'transcript-step';
        var html = '<h4>' + s.no + '. ' + escapeHtml(s.title) +
          ' <span class="tag">[' + s.kind + ']</span></h4><div>' + escapeHtml(s.detail) + '</div>';
        if (s.blocked && s.blocked.length) {
          html += '<ul>';
          s.blocked.forEach(function (bm) {
            html += '<li><b>' + bm.id + '</b>：' + escapeHtml(bm.detail) + '</li>';
          });
          html += '</ul>';
        }
        if (s.assertions && s.assertions.length) {
          html += '<ul>' + s.assertions.map(function (a) {
            return '<li>' + escapeHtml(a) + '</li>';
          }).join('') + '</ul>';
        }
        if (s.sources && s.sources.length) {
          html += '<ul>' + s.sources.map(function (src) {
            return '<li>' + escapeHtml(src.detail) + '</li>';
          }).join('') + '</ul>';
        }
        div.innerHTML = html;
        body.appendChild(div);
      });
      panel.scrollIntoView({ behavior: 'smooth' });
    }).catch(function (err) { flash('error', err.message); });
  }

  function renderAll() {
    renderMeta();
    renderBracket();
    if (state.selected) renderDetail();
  }

  function escapeHtml(s) {
    return String(s).replace(/[&<>"']/g, function (c) {
      return { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c];
    });
  }

  // ---------- 启动 ----------

  $('btn-transcript').addEventListener('click', loadTranscript);
  $('btn-reset').addEventListener('click', function () {
    api('/api/demo/reset', { method: 'POST' }).then(function (view) {
      state.bracket = view;
      state.selected = null;
      hidePreview();
      $('transcript-panel').hidden = true;
      renderAll();
      flash('ok', '演示签表已重置到纠错前状态。');
    }).catch(function (err) { flash('error', err.message); });
  });

  api('/api/brackets/' + DEMO_ID).then(function (view) {
    state.bracket = view;
    renderAll();
  }).catch(function (err) {
    $('meta-body').textContent = '加载失败：' + err.message;
  });
})();
