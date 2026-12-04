import Quill from '../../src/quill.js';
import type ReviewFollow from '../../src/modules/review-follow.js';
import type {
  ReviewFollowSnapshot,
  ReviewSelectionMessage,
} from '../../src/modules/review-follow.js';
import '../../src/assets/snow.styl';
import './demo.css';

interface PeerDef {
  peerId: string;
  name: string;
  color: string;
  /** Initial paragraph (0-based) the simulated selection starts on. */
  line: number;
  /** Number of paragraphs the initial selection spans (1 = collapsed for 0). */
  spanLines: number;
  collapsed?: boolean;
}

const PEERS: PeerDef[] = [
  {
    peerId: 'jia',
    name: '甲 · 文末审阅',
    color: '#dc2626',
    line: 27,
    spanLines: 4,
  },
  {
    peerId: 'yi',
    name: '乙 · 中段协作者',
    color: '#2563eb',
    line: 12,
    spanLines: 3,
  },
  {
    peerId: 'bing',
    name: '丙 · 文首评论',
    color: '#16a34a',
    line: 3,
    spanLines: 0,
    collapsed: true,
  },
];

const PARAGRAPHS = Array.from({ length: 36 }, (_, i) => {
  const base = `第 ${i + 1} 段：reviewFollow 演示长文档，`;
  const tail =
    '这里用真实多行文本验证跨行选区按行绘制矩形、裁到滚动区域，以及 Delta 后续同步映射。';
  return `${base}${tail}${tail}`;
});
const DOC_TEXT = PARAGRAPHS.join('\n');

function lineStart(text: string, line: number): number {
  const lines = text.split('\n');
  let index = 0;
  for (let i = 0; i < line && i < lines.length; i += 1) {
    index += lines[i].length + 1; // +1 for the '\n' unit
  }
  return index;
}

function lineEnd(text: string, line: number): number {
  return lineStart(text, line) + text.split('\n')[line].length;
}

function rangeForPeer(
  text: string,
  peer: PeerDef,
): { index: number; length: number } {
  if (peer.collapsed) {
    return { index: lineStart(text, peer.line), length: 0 };
  }
  const start = lineStart(text, peer.line);
  const end = lineEnd(text, peer.line + peer.spanLines - 1);
  return { index: start, length: end - start };
}

function el<K extends keyof HTMLElementTagNameMap>(
  tag: K,
  className?: string,
  text?: string,
): HTMLElementTagNameMap[K] {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text != null) node.textContent = text;
  return node;
}

interface DemoController {
  quill: Quill;
  follow: ReviewFollow;
  panel: HTMLElement;
  status: HTMLElement;
  logList: HTMLElement;
  seq: Map<string, number>;
  session: Map<string, string>;
  insertCount: number;
  log: (message: string, kind?: 'ok' | 'drop' | 'info') => void;
}

function createController(
  card: HTMLElement,
  editorId: string,
  panelId: string,
  statusId: string,
  logId: string,
): DemoController {
  const panel = document.getElementById(panelId) as HTMLElement;
  const status = document.getElementById(statusId) as HTMLElement;
  const logList = document.getElementById(logId) as HTMLElement;

  // The module emits its initial state during construction, which happens
  // inside `new Quill`; route callbacks through a holder assigned right after.
  const controllerRef: { current: DemoController | null } = { current: null };

  const quill = new Quill(document.getElementById(editorId) as HTMLElement, {
    theme: 'snow',
    placeholder: '在这里输入内容…',
    modules: {
      reviewFollow: {
        scrollMargin: 6,
        onStateChange: (snapshot) => {
          if (controllerRef.current) {
            renderStatus(controllerRef.current, snapshot);
          }
        },
      },
    },
  });
  quill.setText(DOC_TEXT);

  const follow = quill.getModule('reviewFollow') as ReviewFollow;

  const controller: DemoController = {
    quill,
    follow,
    panel,
    status,
    logList,
    seq: new Map(),
    session: new Map(),
    insertCount: 0,
    log(message, kind = 'info') {
      const item = el('li');
      const time = el(
        'span',
        'log-time',
        new Date().toLocaleTimeString('zh-CN', { hour12: false }),
      );
      const body = el(
        'span',
        kind === 'drop' ? 'log-drop' : kind === 'ok' ? 'log-ok' : undefined,
        message,
      );
      item.append(time, body);
      logList.prepend(item);
      while (logList.children.length > 9) logList.lastElementChild?.remove();
    },
  };
  controllerRef.current = controller;

  buildPanel(controller, card);
  bootstrapPeers(controller);
  renderStatus(controller, follow.getState());
  return controller;
}

function bootstrapPeers(controller: DemoController) {
  const { follow } = controller;
  PEERS.forEach((peer) => {
    follow.registerPeer(peer.peerId, { name: peer.name, color: peer.color });
    const sessionId = 'session-1';
    controller.session.set(peer.peerId, sessionId);
    controller.seq.set(peer.peerId, 1);
    follow.openSession(peer.peerId, sessionId);
    const message: ReviewSelectionMessage = {
      peerId: peer.peerId,
      sessionId,
      seq: 1,
      range: rangeForPeer(DOC_TEXT, peer),
    };
    const accepted = follow.receiveMessage(message);
    controller.log(
      `已登记 ${peer.name} 并打开 ${sessionId}，初始选区 ${JSON.stringify(message.range)}（${accepted ? '接受' : '拒绝'}）`,
      'ok',
    );
  });
}

function buildPanel(controller: DemoController, card: HTMLElement) {
  const { panel, follow } = controller;

  // Row 1: follow target switching.
  const followRow = el('div', 'panel-row');
  followRow.appendChild(el('span', 'panel-label', '跟随对象'));
  PEERS.forEach((peer) => {
    const button = el(
      'button',
      'demo-btn follow-btn',
      peer.name.replace(/\s·.*$/, ''),
    );
    button.dataset.peerId = peer.peerId;
    button.style.setProperty('--peer-color', peer.color);
    button.addEventListener('click', () => {
      follow.follow(peer.peerId);
      controller.log(`切换跟随 → ${peer.name}（滚动到其选区末端）`);
    });
    followRow.appendChild(button);
  });
  const stopButton = el('button', 'demo-btn', '停止跟随');
  stopButton.addEventListener('click', () => {
    follow.stopFollow();
    controller.log('停止跟随（装饰保留）');
  });
  followRow.appendChild(stopButton);
  panel.appendChild(followRow);

  // Row 2: pause/resume + demo actions.
  const actionRow = el('div', 'panel-row');
  const pauseButton = el('button', 'demo-btn is-primary', '暂停跟随');
  pauseButton.dataset.role = 'pause-resume';
  pauseButton.addEventListener('click', () => {
    const state = follow.getState();
    if (state.paused) {
      follow.resume();
      controller.log(
        '恢复跟随：跳转到当前目标的最新位置（不重放旧消息）',
        'ok',
      );
    } else {
      follow.pause('demo-button');
      controller.log('手动暂停跟随；远端装饰仍会继续更新');
    }
  });
  actionRow.appendChild(pauseButton);

  const insertButton = el('button', 'demo-btn', '插入正文（API）');
  insertButton.addEventListener('click', () => {
    controller.insertCount += 1;
    const text = `【API 插入的新正文 ${controller.insertCount}】`;
    // Source api: a collaborative/applied update must not pause follow.
    controller.quill.insertText(0, `${text}\n`, Quill.sources.API);
    controller.log(
      `以 source=api 在文首插入「${text}」，所有远端范围经 Delta 同步映射`,
      'ok',
    );
  });
  actionRow.appendChild(insertButton);

  const lateButton = el('button', 'demo-btn is-danger', '模拟甲的迟到消息');
  lateButton.addEventListener('click', () => {
    const sessionId = controller.session.get('jia') ?? 'session-1';
    const staleSeq = (controller.seq.get('jia') ?? 1) - 1;
    const message: ReviewSelectionMessage = {
      peerId: 'jia',
      sessionId,
      seq: Math.max(0, staleSeq),
      // An old message pointing at the very top of the document.
      range: { index: 0, length: 12 },
    };
    const accepted = follow.receiveMessage(message);
    controller.log(
      accepted
        ? '迟到消息被意外接受（不应发生）'
        : `甲的旧 seq=${message.seq} 消息已丢弃（当前 seq=${controller.seq.get('jia')}），视口不被拉动`,
      accepted ? 'drop' : 'drop',
    );
  });
  actionRow.appendChild(lateButton);

  const newSessionButton = el('button', 'demo-btn', '甲重开会话');
  newSessionButton.addEventListener('click', () => {
    const sessionId = `session-${Date.now()}`;
    controller.session.set('jia', sessionId);
    controller.seq.set('jia', 1);
    follow.openSession('jia', sessionId);
    const peer = PEERS.find((p) => p.peerId === 'jia')!;
    const message: ReviewSelectionMessage = {
      peerId: 'jia',
      sessionId,
      seq: 1,
      range: rangeForPeer(DOC_TEXT, peer),
    };
    follow.receiveMessage(message);
    controller.log(
      `甲打开新会话 ${sessionId}：旧范围清空，seq 从 1 重新计数`,
      'ok',
    );
  });
  actionRow.appendChild(newSessionButton);
  panel.appendChild(actionRow);

  // Row 3: registered collaborators with remove + fresh message actions.
  const peerRow = el('div', 'panel-row');
  peerRow.appendChild(el('span', 'panel-label', '协作者'));
  PEERS.forEach((peer) => {
    const chip = el('span', 'peer-chip', peer.name);
    chip.style.setProperty('--peer-color', peer.color);
    const remove = el('button', 'peer-remove', '×');
    remove.title = `移除 ${peer.name}`;
    remove.addEventListener('click', () => {
      follow.removePeer(peer.peerId);
      controller.log(`移除协作者 ${peer.name}：其装饰与排队帧全部失效`, 'drop');
      chip.remove();
      const followBtn = panel.querySelector<HTMLButtonElement>(
        `.follow-btn[data-peer-id="${peer.peerId}"]`,
      );
      if (followBtn) followBtn.disabled = true;
    });
    chip.appendChild(remove);
    peerRow.appendChild(chip);

    const sendButton = el(
      'button',
      'demo-btn',
      `发送${peer.name.replace(/\s·.*$/, '')}新选区`,
    );
    sendButton.addEventListener('click', () => {
      const nextSeq = (controller.seq.get(peer.peerId) ?? 0) + 1;
      controller.seq.set(peer.peerId, nextSeq);
      // Move the simulated selection to a different paragraph each click.
      const offset = nextSeq % 6;
      const def: PeerDef = {
        ...peer,
        line: Math.min(
          DOC_TEXT.split('\n').length - peer.spanLines - 1,
          peer.line + offset * 2,
        ),
      };
      const sessionId = controller.session.get(peer.peerId) ?? 'session-1';
      const message: ReviewSelectionMessage = {
        peerId: peer.peerId,
        sessionId,
        seq: nextSeq,
        range: rangeForPeer(DOC_TEXT, def),
      };
      const accepted = follow.receiveMessage(message);
      controller.log(
        `${peer.name} 新消息 seq=${nextSeq} range=${JSON.stringify(message.range)}（${accepted ? '接受' : '拒绝'}）`,
        'ok',
      );
    });
    peerRow.appendChild(sendButton);
  });
  panel.appendChild(peerRow);

  card.dataset.controllerReady = 'true';
}

function renderStatus(
  controller: DemoController,
  snapshot: ReviewFollowSnapshot,
) {
  const { status } = controller;
  status.replaceChildren();
  const dot = el('span', `status-dot is-${snapshot.status}`);
  status.appendChild(dot);

  let text: string;
  if (snapshot.status === 'idle') {
    text = '未跟随：装饰持续显示；点击上方「跟随」开始滚动视口。';
  } else {
    const target = snapshot.peers.find(
      (peer) => peer.peerId === snapshot.targetPeerId,
    );
    const name = target?.name ?? snapshot.targetPeerId ?? '?';
    text =
      snapshot.status === 'paused'
        ? `已暂停跟随 ${name}：远端装饰仍在更新；点击「暂停跟随」按钮（或状态恢复）继续跟随最新位置。`
        : `正在跟随 ${name}：仅滚动编辑器视口，不移动本地光标、不抢焦点。`;
  }
  status.appendChild(el('span', undefined, text));

  const pauseButton = controller.panel.querySelector<HTMLButtonElement>(
    '[data-role="pause-resume"]',
  );
  if (pauseButton) {
    pauseButton.textContent = snapshot.paused ? '恢复跟随' : '暂停跟随';
    pauseButton.disabled = snapshot.targetPeerId == null;
  }
  controller.panel
    .querySelectorAll<HTMLButtonElement>('.follow-btn')
    .forEach((button) => {
      button.classList.toggle(
        'is-active',
        button.dataset.peerId === snapshot.targetPeerId,
      );
    });
}

// Boot the two independent editors.
const cards = document.querySelectorAll<HTMLElement>('.demo-card');
createController(cards[0], 'editor-a', 'panel-a', 'status-a', 'log-a');
createController(cards[1], 'editor-b', 'panel-b', 'status-b', 'log-b');
