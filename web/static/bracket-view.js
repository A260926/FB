// bracket-view.js 是无副作用的纯展示辅助：
// 同一份代码既在浏览器里被 app.js 使用，也能在 Node 测试中被 require，
// 用于把后端签表快照翻译成中文状态标签与各轮来源说明。
(function (global) {
  'use strict';

  var STATUS_LABELS = {
    pending: '未录入',
    finished: '已确认',
    walkover: '弃权',
    bye: '轮空'
  };

  function statusLabel(status) {
    return STATUS_LABELS[status] || status;
  }

  function playerName(bracket, seed) {
    if (!seed) return '空位';
    var found = null;
    for (var i = 0; i < bracket.players.length; i++) {
      if (bracket.players[i].seed === seed) { found = bracket.players[i]; break; }
    }
    return found ? found.seed + '号 ' + found.name : seed + '号';
  }

  function roundName(round, totalRounds) {
    var names = { 1: '首轮' };
    if (round === totalRounds) return '决赛';
    if (round === totalRounds - 1 && totalRounds >= 3) return '半决赛';
    if (round === totalRounds - 2 && totalRounds >= 4) return '四分之一决赛';
    return names[round] || ('第' + round + '轮');
  }

  // sourceOf 返回某场某槽位（slot=0 左、1 右）的来源描述。
  // kind: seed | empty | bye | win | pending
  function sourceOf(bracket, round, index, slot) {
    var match = bracket.rounds[round - 1][index];
    var seed = slot === 0 ? match.slotA : match.slotB;
    if (round === 1) {
      if (!seed) return { kind: 'empty', label: '签表空位', detail: '镜像签位上没有选手' };
      return {
        kind: 'seed',
        label: playerName(bracket, seed),
        detail: '首轮种子位：' + playerName(bracket, seed)
      };
    }
    var fedIndex = match.fedFrom[slot];
    var parent = bracket.rounds[round - 2][fedIndex];
    if (parent.status === 'bye') {
      return {
        kind: 'bye',
        label: playerName(bracket, parent.winner),
        detail: playerName(bracket, parent.winner) + ' 因对手槽位为空，轮空自动晋级'
      };
    }
    if (parent.status === 'finished') {
      return {
        kind: 'win',
        label: playerName(bracket, parent.winner),
        detail: playerName(bracket, parent.winner) + ' 在 ' + parent.id +
          ' 以 ' + parent.scoreA + ':' + parent.scoreB + ' 获胜晋级'
      };
    }
    if (parent.status === 'walkover') {
      return {
        kind: 'win',
        label: playerName(bracket, parent.winner),
        detail: playerName(bracket, parent.winner) + ' 因 ' +
          playerName(bracket, parent.walkLoser) + ' 弃权而晋级'
      };
    }
    // pending：区分双空位与尚未开赛。
    if (!parent.slotA && !parent.slotB) {
      return { kind: 'empty', label: '空位', detail: '上游为双空位，不产生选手' };
    }
    return { kind: 'pending', label: '待定', detail: '上游 ' + parent.id + ' 尚未确认胜者' };
  }

  // summarizeMatch 生成对阵卡片的一行中文摘要。
  function summarizeMatch(bracket, m) {
    var a = playerName(bracket, m.slotA);
    var b = playerName(bracket, m.slotB);
    switch (m.status) {
      case 'finished':
        return a + ' ' + m.scoreA + ':' + m.scoreB + ' ' + b + '，胜者 ' + playerName(bracket, m.winner);
      case 'walkover':
        return a + ' vs ' + b + '，' + playerName(bracket, m.walkLoser) + ' 弃权';
      case 'bye':
        return playerName(bracket, m.winner) + ' 轮空自动晋级';
      default:
        if (!m.slotA && !m.slotB) return '双空位：不产生选手';
        return a + ' vs ' + b + '（未录入）';
    }
  }

  // diffPreview 对比试算前后快照，列出发生变化的对阵。
  function diffPreview(before, after) {
    var changes = [];
    for (var r = 0; r < before.rounds.length; r++) {
      for (var i = 0; i < before.rounds[r].length; i++) {
        var x = before.rounds[r][i];
        var y = after.rounds[r][i];
        if (JSON.stringify(x) !== JSON.stringify(y)) {
          changes.push({
            id: y.id,
            before: summarizeMatch(before, x),
            after: summarizeMatch(after, y)
          });
        }
      }
    }
    return changes;
  }

  var api = {
    statusLabel: statusLabel,
    playerName: playerName,
    roundName: roundName,
    sourceOf: sourceOf,
    summarizeMatch: summarizeMatch,
    diffPreview: diffPreview
  };

  if (typeof module !== 'undefined' && module.exports) {
    module.exports = api;
  }
  global.BracketView = api;
})(typeof globalThis !== 'undefined' ? globalThis : this);
