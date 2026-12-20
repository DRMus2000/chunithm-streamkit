// chunithm-streamkit — 叠层运行态统一推导
// flow.ok 为真时以游戏流程对象为准；流程对象丢失时，用 chart_active / 判定计数
// 保守推断「游玩中 / 单曲结算」。纯函数式状态机（只改传入的 tracker），浏览器和
// Node 单测共用。
(function (root, factory) {
  var api = factory();
  if (typeof module === 'object' && module.exports) module.exports = api;
  if (root) root.CskRuntime = api;
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  var MIN_SCORE = 1, MAX_SCORE = 1010000;

  function validScore(v) { return v > 0 && v <= MAX_SCORE; }

  function clearRound(p) {
    p.mode = '';
    p.roundActive = false;
    p.sawLive = false;
    p.lastJudged = 0;
    p.lastKey = '';
    p.baselineResult = 0;
    p.resultLatched = false;
    p.lastResult = 0;
    p.stable = 0;
  }

  function resetTracker(p) {
    clearRound(p);
    p.authPhase = '';
  }

  function pack(source, playing, result, index, group, estimated, inGameOverride) {
    var inGame = (typeof inGameOverride === 'boolean') ? inGameOverride : !!(playing || result);
    return {
      source: source,
      playing: !!playing,
      result: !!result,
      inGame: inGame,
      index: index,
      group: group || (playing ? 'play' : (result ? 'result' : 'idle')),
      estimated: !!estimated,
      phase: playing ? 'playing' : (result ? 'result' : 'idle')
    };
  }

  function idle(source, estimated) { return pack(source || 'none', false, false, -1, 'idle', !!estimated); }

  // 0.4.10+：chart_active 明确表示正在谱面内。
  function deriveWithFlag(p, g, raw, judged, key, result, scoreCur, nt) {
    var flagActive = g.chart_active === true;
    if (flagActive && raw) {
      var newRound = !p.roundActive || judged < p.lastJudged || key !== p.lastKey;
      if (newRound) {
        p.roundActive = true;
        p.sawLive = judged > 0;
        p.baselineResult = result;
        p.resultLatched = false;
        p.lastResult = 0;
        p.stable = 0;
      } else if (judged > p.lastJudged) {
        p.sawLive = true;
      }
      p.lastJudged = judged;
      p.lastKey = key;
      return pack('fallback', true, false, 11, 'play', true);
    }

    // 本局刚刚从「真实谱面活动」落下：这才有资格进入单曲结算。
    if (p.roundActive) {
      p.roundActive = false;
      p.stable = 0;
      if (p.sawLive && result > 0 && (raw || judged > 0)) {
        p.resultLatched = true;
        p.lastResult = result;
        p.lastJudged = judged;
        p.lastKey = key;
        return pack('fallback', false, true, 12, 'result', true);
      }
      p.resultLatched = false;
      p.sawLive = false;
      p.lastJudged = judged;
      p.lastKey = key;
      return idle('fallback', true);
    }

    if (p.resultLatched) {
      // 计数回落或换曲 = 新一局已经开始，旧结算分作废。
      if (judged < p.lastJudged || (p.lastKey && key !== p.lastKey)) {
        p.resultLatched = false;
        p.lastResult = 0;
        p.lastJudged = judged;
        p.lastKey = key;
        return idle('fallback', true);
      }
      if (raw && result > 0) {
        p.lastResult = result;
        return pack('fallback', false, true, 12, 'result', true);
      }
      p.resultLatched = false;
      return idle('fallback', true);
    }

    // 页面重载 / 刚丢掉 flow 时，只有 flow 刚才明确报告结算，才接受静态残留。
    if (p.authHint === 'result' && raw && judged > 0 && result > 0) {
      p.resultLatched = true;
      p.sawLive = true;
      p.lastResult = result;
      p.baselineResult = result;
      p.lastJudged = judged;
      p.lastKey = key;
      return pack('fallback', false, true, 12, 'result', true);
    }
    return idle('fallback', true);
  }

  // 旧插件没有 chart_active：用「判定计数回落再回升 / 换曲」划新的一局；
  // 开新局时把上一局残留的 result_score 记为基线，只有它变化、本局打完、
  // 或 result_score==score_cur 才认结算，避免同曲重开在开局被旧结果骗到。
  function deriveLegacy(p, g, raw, judged, key, result, scoreCur, nt) {
    if (!raw) {
      if (p.roundActive) {
        p.roundActive = false;
        if (p.sawLive && result > 0) {
          p.resultLatched = true;
          p.lastResult = result;
        } else {
          p.resultLatched = false;
        }
      }
      if (p.resultLatched && result > 0) return pack('fallback', false, true, 12, 'result', true);
      return idle('fallback', true);
    }

    if (judged === 0) {
      // 计数清零：无论 result_score 是否还是上一局的值，都不是结算。
      p.roundActive = false;
      p.resultLatched = false;
      p.sawLive = false;
      p.lastJudged = 0;
      p.lastKey = key;
      p.baselineResult = result;
      p.stable = 0;
      return idle('fallback', true);
    }

    if (p.authHint === 'result' && !p.roundActive && result > 0) {
      p.roundActive = false;
      p.resultLatched = true;
      p.sawLive = true;
      p.lastResult = result;
      p.baselineResult = result;
      p.lastJudged = judged;
      p.lastKey = key;
      return pack('fallback', false, true, 12, 'result', true);
    }

    if (p.resultLatched) {
      if (key === p.lastKey && judged === p.lastJudged && result > 0) {
        p.lastResult = result;
        return pack('fallback', false, true, 12, 'result', true);
      }
      // 计数变化或换曲：旧结算不再成立，下面按新一轮处理。
      p.resultLatched = false;
      p.lastResult = 0;
    }

    if (!p.roundActive || key !== p.lastKey || judged < p.lastJudged) {
      var freshStart = !p.roundActive && judged > 0;
      p.roundActive = true;
      p.sawLive = true;
      p.lastJudged = judged;
      p.lastKey = key;
      p.baselineResult = result; // 可能是上一局残留，封存为基线
      p.stable = 0;
      return pack('fallback', true, false, 11, 'play', true);
    }

    if (judged > p.lastJudged) {
      p.lastJudged = judged;
      p.sawLive = true;
      p.stable = 0;
    }

    // 判定计数原地不动：可能是歌曲中的停顿，也可能结算 hook 已写分。
    var changed = result > 0 && result !== p.baselineResult;
    var complete = result > 0 && nt > 0 && judged >= nt;
    var curFinal = result > 0 && scoreCur > 0 && result === scoreCur;
    if (p.sawLive && (changed || complete || curFinal)) {
      p.resultLatched = true;
      p.lastResult = result;
      p.stable = 0;
      return pack('fallback', false, true, 12, 'result', true);
    }
    p.stable++;
    return pack('fallback', true, false, 11, 'play', true);
  }

  function derive(p, s, now) {
    p = p || {};
    s = s || {};
    var g = s.game || {}, f = s.flow || {};
    var musicId = g.music_id | 0;
    var flowOk = !!f.ok;
    var idx = flowOk ? (f.index | 0) : -1;

    if (flowOk) {
      clearRound(p);
      p.authPhase = idx === 11 ? 'playing' : ((idx >= 12 && idx <= 14) ? 'result' : 'other');
      var playing = idx === 11;
      var result = idx >= 12 && idx <= 14;
      // 保持旧版卡片语义：flow 模式下 11/12/13 才算 inGame。
      var inGame = idx === 11 || idx === 12 || idx === 13;
      return pack('flow', playing, result, idx, f.group || '', false, inGame);
    }

    if (s.demo && musicId > 0) {
      resetTracker(p);
      return pack('demo', true, false, 11, 'play', false);
    }

    // 只在非 flow 状态消费上一帧的权威提示。
    var hint = p.authPhase || '';
    p.authPhase = '';
    p.authHint = hint;

    var raw = g.in_game === true;
    var judged = (g.justice_crit | 0) + (g.justice | 0) + (g.attack | 0) + (g.miss | 0);
    var resultScore = g.result_score | 0;
    if (!validScore(resultScore)) resultScore = 0;
    var scoreCur = g.score_cur | 0;
    if (!validScore(scoreCur)) scoreCur = 0;
    var nt = Math.max(g.note_total | 0, 0);
    var diff = (typeof g.difficulty === 'number') ? g.difficulty : -1;
    var key = musicId + ':' + diff;

    var modern = typeof g.chart_active === 'boolean';
    var mode = modern ? 'flag' : 'legacy';
    if (p.mode && p.mode !== 'flag' && p.mode !== 'legacy') clearRound(p);
    if (p.mode && p.mode !== mode) clearRound(p);
    p.mode = mode;
    var out = modern ? deriveWithFlag(p, g, raw, judged, key, resultScore, scoreCur, nt)
                     : deriveLegacy(p, g, raw, judged, key, resultScore, scoreCur, nt);
    p.authHint = '';
    return out;
  }

  return {
    derive: derive,
    reset: resetTracker,
    _validScore: validScore
  };
});
