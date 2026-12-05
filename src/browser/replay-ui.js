/*!
 * 回放器 UI 控制器：录制 live 帧 -> trace；播放/暂停/拖动/变速；
 * 导出/导入 JSON；轨迹日志与完整时间线画布。
 * 回放模式下由 app 主循环把 trace 原始快照重新送入 Station 管线。
 */
(function () {
  'use strict';
  const TS = window.TS || (window.TS = {});
  const { $, el, toast } = TS.Dom;
  const { ReplayPlayer } = TS.Recorder;
  const { drawTraceChart } = TS.ComparisonView;
  const { ACTION_DEFS } = TS.Actions;

  class ReplayUI {
    constructor(station, hooks) {
      this.station = station;
      this.hooks = hooks || {};
      this.recBtn = $('#recBtn');
      this.playBtn = $('#playBtn');
      this.pauseBtn = $('#pauseBtn');
      this.stopBtn = $('#stopReplayBtn');
      this.speedSelect = $('#speedSelect');
      this.range = $('#timelineRange');
      this.timeLabel = $('#timeLabel');
      this.exportBtn = $('#exportTraceBtn');
      this.importBtn = $('#importTraceBtn');
      this.fileInput = $('#importTraceFile');
      this.canvas = $('#replayCanvas');
      this.logEl = $('#traceLog');
      this.player = new ReplayPlayer(null);
      /** app 循环据此决定走回放还是实时 */
      this.replayActive = false;
      this._dragging = false;
      this._lastDt = performance.now();
      this._bind();
      this._renderLog(null);
      this.draw();
    }

    get trace() { return this.station.recorder.trace || this.player.trace; }
    get recording() { return this.station.recorder.recording; }

    _bind() {
      this.recBtn.addEventListener('click', () => this.toggleRecord());
      this.playBtn.addEventListener('click', () => this.play());
      this.pauseBtn.addEventListener('click', () => this.pause());
      this.stopBtn.addEventListener('click', () => this.stop());
      this.speedSelect.addEventListener('change', () => this.player.setSpeed(Number(this.speedSelect.value)));
      this.range.addEventListener('pointerdown', () => { this._dragging = true; });
      window.addEventListener('pointerup', () => { this._dragging = false; });
      this.range.addEventListener('input', () => {
        const dur = this.player.duration || 0;
        const t = (Number(this.range.value) / 1000) * dur;
        this._enterReplay();
        this.player.seek(t);
        this._syncTransport();
        this.draw();
      });
      this.exportBtn.addEventListener('click', () => this.exportJSON());
      this.importBtn.addEventListener('click', () => this.fileInput.click());
      this.fileInput.addEventListener('change', () => this.importFile(this.fileInput.files && this.fileInput.files[0]));
    }

    toggleRecord() {
      const rec = this.station.recorder;
      if (!rec.recording) {
        this._exitReplay();
        rec.start({ source: 'training-station-ui' });
        this.recBtn.classList.add('recording');
        this.recBtn.innerHTML = '<span class="rec-dot"></span>停止记录';
        this.playBtn.disabled = true; this.pauseBtn.disabled = true; this.stopBtn.disabled = true;
        this.exportBtn.disabled = true;
        this._renderLog(null);
        toast('● 开始记录：请在训练台操作（手柄/键盘/虚拟面板/材料）', 'ok');
      } else {
        const trace = rec.stop();
        this.recBtn.classList.remove('recording');
        this.recBtn.innerHTML = '<span class="rec-dot"></span>开始记录';
        this.player.setTrace(trace);
        this.playBtn.disabled = !trace.frames.length;
        this.pauseBtn.disabled = true;
        this.stopBtn.disabled = !trace.frames.length;
        this.exportBtn.disabled = !trace.frames.length;
        this.range.value = 0;
        this._renderLog(trace);
        this.draw();
        toast(`记录完成：${trace.frames.length} 帧 / ${trace.duration.toFixed(1)}s，可播放或导出`, 'ok');
      }
    }

    play() {
      if (!this.trace || !this.trace.frames.length) { toast('还没有可播放的记录', 'err'); return; }
      if (this.player.trace !== this.trace) this.player.setTrace(this.trace);
      this._enterReplay();
      this.player.play();
      this._syncTransport();
    }

    pause() { this.player.pause(); this._syncTransport(); }

    stop() {
      this.player.pause();
      this.player.seek(0);
      this._syncTransport();
      this.draw();
    }

    _enterReplay() {
      if (!this.replayActive) {
        this.replayActive = true;
        if (this.hooks.onReplayEnter) this.hooks.onReplayEnter();
      }
    }

    _exitReplay() {
      if (this.replayActive) {
        this.replayActive = false;
        this.player.pause();
        if (this.hooks.onReplayExit) this.hooks.onReplayExit();
      }
    }

    /** app rAF 每帧调用；dtMs 为真实帧间隔。 */
    frame(dtMs) {
      const now = performance.now();
      const dt = dtMs == null ? now - this._lastDt : dtMs;
      this._lastDt = now;
      if (this.recording) {
        this.station.recordFrame(now);
      }
      if (this.replayActive) {
        this.player.update(dt);
        this._syncTransport();
        this.draw();
        if (!this.player.playing && this.player.cursor >= this.player.duration - 1e-6) {
          this.pauseBtn.disabled = true;
          this.playBtn.disabled = false;
        }
      }
    }

    /** 返回本帧回放快照（app 用于重放管线）；非回放返回 null。 */
    replaySnapshots() {
      if (!this.replayActive || !this.player.trace) return null;
      return this.player.snapshotsAt(this.player.cursor);
    }

    get cursor() { return this.player.cursor; }

    _syncTransport() {
      const dur = this.player.duration || (this.trace && this.trace.duration) || 0;
      if (!this._dragging) {
        this.range.value = dur ? Math.round((this.player.cursor / dur) * 1000) : 0;
      }
      this.timeLabel.textContent = `${this.player.cursor.toFixed(1)}s / ${dur.toFixed(1)}s`;
      this.playBtn.disabled = this.recording || !this.trace || !this.trace.frames.length || this.player.playing;
      this.pauseBtn.disabled = !this.player.playing;
    }

    draw() {
      drawTraceChart(this.canvas, this.trace, this.player.cursor);
    }

    _renderLog(trace) {
      this.logEl.innerHTML = '';
      if (!trace) {
        this.logEl.appendChild(el('div', { class: 'tl-row' }, '（记录后这里显示帧摘要与边沿）'));
        return;
      }
      const frag = document.createDocumentFragment();
      let shown = 0;
      for (let i = trace.frames.length - 1; i >= 0 && shown < 220; i--) {
        const f = trace.frames[i];
        const active = Object.entries(f.actions || {}).filter(([, src]) => Array.isArray(src) && src.length);
        const edgeText = (f.edges || []).slice(0, 3).map((e) => `${e.type === 'press' ? '↓' : '↑'}${TS.Sources.parseSourceId(e.sourceId).family === 'pad' ? e.sourceId.split(':').slice(0, 2).join(':') : e.sourceId}`).join(' ');
        const row = el('div', { class: 'tl-row', title: `帧 ${i}` }, [
          el('span', { class: 'tl-t' }, f.t.toFixed(2) + 's'),
          el('span', { class: 'tl-a' }, active.length ? active.map(([id]) => ACTION_DEFS.find((d) => d.id === id)?.short || id).join('') : '·'),
          el('span', null, edgeText || '')
        ]);
        frag.appendChild(row);
        shown++;
      }
      this.logEl.appendChild(frag);
    }

    exportJSON() {
      const json = this.station.recorder.exportJSON();
      const blob = new Blob([json], { type: 'application/json' });
      const url = URL.createObjectURL(blob);
      const a = document.createElement('a');
      const stamp = new Date().toISOString().replace(/[:.]/g, '-').slice(0, 19);
      a.href = url;
      a.download = `training-station-trace-${stamp}.json`;
      document.body.appendChild(a);
      a.click();
      a.remove();
      setTimeout(() => URL.revokeObjectURL(url), 4000);
      toast('回放文件已导出（纯 JSON，可离线保存）', 'ok');
    }

    importFile(file) {
      if (!file) return;
      const reader = new FileReader();
      reader.onload = () => {
        try {
          const trace = this.station.recorder.loadJSON(String(reader.result));
          this._exitReplay();
          this.player.setTrace(trace);
          this.playBtn.disabled = !trace.frames.length;
          this.pauseBtn.disabled = true;
          this.stopBtn.disabled = !trace.frames.length;
          this.exportBtn.disabled = !trace.frames.length;
          this.range.value = 0;
          this._renderLog(trace);
          this.draw();
          toast(`已导入回放：${trace.frames.length} 帧 / ${trace.duration.toFixed(1)}s`, 'ok');
        } catch (err) {
          toast('导入失败：' + (err.message || err), 'err');
        }
      };
      reader.onerror = () => toast('读取文件失败', 'err');
      reader.readAsText(file);
    }
  }

  TS.ReplayUI = { ReplayUI };
})();
