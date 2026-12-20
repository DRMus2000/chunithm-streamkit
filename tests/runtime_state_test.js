// Node regression checks for web/runtime_state.js
const assert = require('assert');
const R = require('../web/runtime_state.js');

const counts = (jc, ju = 0, at = 0, mi = 0) => ({
  justice_crit: jc, justice: ju, attack: at, miss: mi
});
const flow = (index, ok = true) => ({ ok, index, group: index === 11 ? 'play' : 'result' });
const game = (extra) => Object.assign({
  music_id: 2584, difficulty: 3, in_game: true, chart_active: false,
  note_total: 2380, result_score: 0, score_cur: 0
}, counts(0), extra || {});
const state = (g, f) => ({ game: g, flow: f || { ok: false, index: -1, group: 'idle' } });

// 1. flow.ok 永远权威。
let p = {};
let r = R.derive(p, state(game({ in_game: false, chart_active: false }), flow(11)), 1);
assert.strictEqual(r.source, 'flow'); assert.strictEqual(r.playing, true); assert.strictEqual(r.inGame, true);
r = R.derive(p, state(game({ result_score: 1009966 }), flow(12)), 2);
assert.strictEqual(r.result, true); assert.strictEqual(r.inGame, true);
r = R.derive(p, state(game(), flow(14)), 3);
assert.strictEqual(r.result, true); assert.strictEqual(r.inGame, false);

// 2. 游玩中丢 flow：chart_active 仍在就继续显示游玩中，旧 result_score 不干扰。
p = {};
R.derive(p, state(game({ chart_active: true }), flow(11)), 10);
r = R.derive(p, state(game({ chart_active: true, result_score: 900000, score_cur: 5000, justice_crit: 10 })), 11);
assert.strictEqual(r.source, 'fallback'); assert.strictEqual(r.estimated, true);
assert.strictEqual(r.playing, true); assert.strictEqual(r.result, false); assert.strictEqual(r.inGame, true);

// 3. 本局真实活动落下 → 单曲结算；仍处于结算时保持。
const finalGame = game({ chart_active: false, result_score: 1009966, score_cur: 1009966 }, );
Object.assign(finalGame, counts(2372, 8));
r = R.derive(p, state(finalGame), 12);
assert.strictEqual(r.result, true); assert.strictEqual(r.inGame, true);
r = R.derive(p, state(Object.assign({}, finalGame)), 13);
assert.strictEqual(r.result, true);

// 4. 同曲重开：计数清零 / chart_active 再次置起都不能被上一局 result_score 判成结算。
const replayStart = Object.assign({}, finalGame, counts(0), { chart_active: false, score_cur: 0, result_score: 1009966 });
r = R.derive(p, state(replayStart), 14);
assert.strictEqual(r.result, false); assert.strictEqual(r.playing, false); assert.strictEqual(r.inGame, false);
r = R.derive(p, state(Object.assign({}, replayStart, { chart_active: true })), 15);
assert.strictEqual(r.playing, true); assert.strictEqual(r.result, false);
const replayFirstNote = Object.assign({}, replayStart, counts(1), { chart_active: true, score_cur: 101 });
r = R.derive(p, state(replayFirstNote), 16);
assert.strictEqual(r.playing, true); assert.strictEqual(r.result, false);

// 5. 结算时丢 flow：上一帧 flow=12 的权威提示可以接住静态成绩。
p = {};
R.derive(p, state(Object.assign({}, finalGame), flow(12)), 20);
r = R.derive(p, state(Object.assign({}, finalGame)), 21);
assert.strictEqual(r.source, 'fallback'); assert.strictEqual(r.result, true);
// 但在菜单里丢 flow，不能被菜单里残留的旧成绩骗成结算。
p = {};
R.derive(p, state(game({ chart_active: false, result_score: 1009966, score_cur: 1009966 }, ), flow(6)), 22);
r = R.derive(p, state(Object.assign({}, finalGame)), 23);
assert.strictEqual(r.result, false); assert.strictEqual(r.playing, false); assert.strictEqual(r.inGame, false);

// 6. chart_active 卡在 true：计数回落再回升也算同一新局，但仍只显示游玩中。
p = {};
let active = game({ chart_active: true });
Object.assign(active, counts(2372, 8), { result_score: 1009966 });
assert.strictEqual(R.derive(p, state(active), 30).playing, true);
let nextActive = Object.assign({}, active, counts(0), { score_cur: 0 });
assert.strictEqual(R.derive(p, state(nextActive), 31).playing, true);
r = R.derive(p, state(Object.assign({}, nextActive, counts(1), { score_cur: 101 })), 32);
assert.strictEqual(r.playing, true); assert.strictEqual(p.baselineResult, 1009966);

// 7. 老插件（无 chart_active）：flow 丢失后按判定计数推断。
p = {};
R.derive(p, state(game({ chart_active: undefined }), flow(11)), 40);
const legacy = game({ chart_active: undefined, result_score: 900000 });
Object.assign(legacy, counts(100), { score_cur: 42000 });
r = R.derive(p, state(legacy), 41);
assert.strictEqual(r.playing, true); assert.strictEqual(p.baselineResult, 900000);
r = R.derive(p, state(Object.assign({}, legacy, counts(2380), { result_score: 1000000, score_cur: 1000000 })), 42);
assert.strictEqual(r.result, true); assert.strictEqual(r.inGame, true);

// 同曲重开：判定计数清零但 in_game 粘成 true，旧 result_score 还在 → 必须待机，不能结算。
const legacyRestart = Object.assign({}, legacy, counts(0), { result_score: 1000000, score_cur: 0 });
r = R.derive(p, state(legacyRestart), 43);
assert.strictEqual(r.result, false); assert.strictEqual(r.playing, false); assert.strictEqual(r.inGame, false);
r = R.derive(p, state(Object.assign({}, legacyRestart, counts(1), { score_cur: 101 })), 44);
assert.strictEqual(r.playing, true); assert.strictEqual(r.result, false);

// 上一局和这一局同分：result_score 没变化，但 score_cur==result_score 且判定已到物量 → 本轮结算。
const sameScoreEnd = Object.assign({}, legacyRestart, counts(2380, 0, 0, 0), { result_score: 1000000, score_cur: 1000000 });
r = R.derive(p, state(sameScoreEnd), 45);
assert.strictEqual(r.result, true);

// 8. 演示模式：带真曲目的假对局仍走游玩中；离线演示（music_id=0）保持待机。
p = {};
r = R.derive(p, { demo: true, game: { in_game: true, music_id: 123 } }, 50);
assert.strictEqual(r.source, 'demo'); assert.strictEqual(r.playing, true); assert.strictEqual(r.inGame, true);
r = R.derive(p, { demo: true, game: { in_game: false, music_id: 0 } }, 51);
assert.strictEqual(r.playing, false); assert.strictEqual(r.inGame, false);

console.log('runtime state fallback OK');
