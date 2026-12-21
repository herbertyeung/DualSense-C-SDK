'use strict';
const byId = (id) => document.getElementById(id);
const game = byId('game');
const lane = byId('lane');
const ctx = lane.getContext('2d');
const judge = byId('judge');
const duration = 30;
const perfectWindow = 0.064;
const goodWindow = 0.135;
const reduced = matchMedia('(prefers-reduced-motion: reduce)');
let quietMotion = reduced.matches;
let muted = false;
let soundtrack;
let state = 'ready';
let today, seed, notes, stats;
let width, height;
let popTime = -1,
  popGrade,
  judgeTime,
  pressTime = -1;

let nextNote, lastCount, scheduleId;
let opening = false;
let sessionBest = 0;
const controller = new DualSenseWeb();
const padButton = byId('pad');
const originalHint = byId('hint').innerHTML;
let english = false;
const loopback = location.hostname === '127.0.0.1';
const tr = (zh, en) => (english ? en : zh);
let newRecord = false;
let padMessage = '';
function loadLanguage() {
  try {
    english = loopback
      ? document.cookie.split('; ').includes('ds5CampLang=en')
      : localStorage.getItem('ds5CampLang') === 'en';
  } catch {}
}
function updateHint() {
  byId('padLabel').textContent = dual ? tr('断开 PS5 手柄', 'Disconnect PS5') : tr('连接 PS5 手柄', 'Connect DualSense');
  const hint = byId('hint');
  if (padMessage === 'lost')
    hint.textContent = tr(
      '手柄已断开，请重新连接或用空格开始',
      'Disconnected. Reconnect or press Space.'
    );
  else if (padMessage === 'error')
    hint.textContent = tr(
      '连接失败，请确认已用 USB 数据线连接 DualSense',
      'Check your DualSense USB cable and try again.'
    );
  else if (dual)
    hint.textContent = tr('蓝 R2　红 L2　·　按 × 开始', 'Blue R2 · Red L2 · Press × to start');
  else hint.innerHTML = tr(originalHint, 'At the gold line, <b>tap</b> or press <kbd>Space</kbd>');
}
function applyLanguage() {
  document.documentElement.lang = tr('zh-CN', 'en');
  document.title = tr('Beat Rush · 节拍全垒打', 'Beat Rush · Home Run');
  for (const el of document.querySelectorAll('[data-en]')) {
    el.dataset.zh ??= el.textContent;
    el.textContent = tr(el.dataset.zh, el.dataset.en);
  }
  for (const [id, zh, en] of [
    ['sound', '静音', 'Mute'],
    ['motion', '减弱动效', 'Reduce motion'],
    ['pause', '暂停', 'Pause'],
  ]) {
    const btn = byId(id);
    btn.title = tr(zh, en);
    btn.setAttribute('aria-label', btn.title);
  }
  for (const button of document.querySelectorAll('.language')) button.textContent = tr('EN', '中文');
  const back = byId('sdkBack');
  if (back) back.textContent = tr('‹ SDK 营地', '‹ SDK Camp');
  updateHint();
  updateBest();
  byId('again').textContent = state === 'done' ? tr('再来一次', 'Play again') : tr('继续挑战', 'Resume');
  if (state === 'done') renderResults();
  if (state === 'playing' && lastCount !== -1)
    byId('playHint').textContent = tr('跟着四声预备拍', 'Count in · four beats');
}
function switchLanguage() {
  english = !english;
  const code = tr('zh', 'en');
  try {
    if (loopback)
      document.cookie = 'ds5CampLang=' + code + '; SameSite=Strict; Path=/; Max-Age=31536000';
    else localStorage.setItem('ds5CampLang', code);
  } catch {}
  applyLanguage();
}
for (const button of document.querySelectorAll('.language')) button.onclick = switchLanguage;
loadLanguage();
let dual = false;
let perfectChain = 0;
let pulseUntil = 0;
let motors = [0, 0];
let impactSide = '';
const readyTrigger = { mode: 'resistance', start: 0.18, force: 0.16 };
const hitTrigger = { mode: 'vibration', start: 0.12, force: 0.39, hz: 44 };
const triggerHeld = { left: false, right: false };
function triggerEdge(side, value) {
  if (value <= 0.095) triggerHeld[side] = false;
  if (triggerHeld[side] || value < 0.24) return false;
  triggerHeld[side] = true;
  return true;
}
let lastPacket = '';

let busyPad = false;
let blindHits = 0;
let blindDelta = 0;

function blind(time) {
  return time >= 28 && time < 30;
}
function scoreKey() {
  return (dual ? 'beat-rush-blade-dual-' : 'beat-rush-blade-') + today;
}
function padMode(enabled) {
  dual = enabled;
  triggerHeld.left = triggerHeld.right = false;
  padMessage = '';
  updateHint();
  today = '';
  dailyChallenge();
}
function padLost() {
  if (!dual) return;
  if (state === 'playing') pause();
  if (state === 'paused') home();
  padMode(false);
  padMessage = 'lost';
  updateHint();
}
function sendPad(light, rumble, active = false, side = '') {
  if (!controller.usb) return;
  if (!byId('rumble').checked) rumble = [0, 0];
  if (!byId('triggers').checked) {
    active = false;
    side = '';
  }
  const packet = [...light, ...rumble, active, side].join(',');
  if (packet === lastPacket) return;
  lastPacket = packet;
  const idle = active ? readyTrigger : undefined;
  controller
    .setFeedback({
      light,
      rumble,
      left: side === 'left' ? hitTrigger : idle,
      right: side === 'right' ? hitTrigger : idle,
    })
    .catch(async (error) => {
      console.warn(error);
      padLost();
      await controller.disconnect();
    });
}
function neutralPad() {
  pulseUntil = 0;
  sendPad([0, 0, 0], [0, 0]);
}
function padFrame(now) {
  if (!dual) return;
  if (!controller.usb) {
    padLost();
    return;
  }
  const snapshot = controller.read();
  if (!snapshot) {
    padLost();
    return;
  }
  if (!document.hasFocus() || document.hidden) {
    neutralPad();
    return;
  }
  const buttons = snapshot.pressed;
  const right = triggerEdge('right', snapshot.rightTrigger) || !!(buttons & 2);
  const left = triggerEdge('left', snapshot.leftTrigger) || !!(buttons & 4);
  if (buttons & 512) {
    if (state === 'playing') pause();
    else if (state === 'paused') resume();
  } else if (state === 'playing' && (right || left)) {
    strike({ timeStamp: now }, right && left ? 'both' : right ? 'X' : 'O');
  } else if (buttons & 2) {
    if (state === 'ready' || state === 'done') start();
    else if (state === 'paused') resume();
  }
  if (state !== 'playing') {
    if (state === 'ready') sendPad([0, 35, 75], [0, 0]);
    return;
  }
  const t = audioTime();
  if (t >= 27.855) {
    neutralPad();
    return;
  }
  const beat = Math.floor(t * 2);
  const phase = t * 2 - beat;
  const peak = beat % 4 === 0 ? 255 : 145;
  const level = quietMotion
    ? 55
    : Math.min(255, Math.round((peak * (0.11 + 0.89 * Math.exp(-phase * 5))) / 8) * 8);
  const pink = notes[nextNote]?.key === 'O';
  const light = pink ? [level, 0, Math.round(level * 0.34)] : [0, Math.round(level * 0.62), level];
  const contact = now < pulseUntil;
  sendPad(light, contact ? motors : [0, 0], true, contact ? impactSide : '');
}
const optionsButton = byId('feedbackSettings');
const optionsBox = byId('feedbackBox');
function displayFeedback(show) {
  optionsBox.hidden = !show;
  optionsButton.setAttribute('aria-expanded', String(show));
}
const usbAvailable = !!navigator.hid && location.protocol !== 'file:';
optionsButton.hidden = !usbAvailable;
optionsButton.onclick = () => displayFeedback(optionsBox.hidden);
optionsBox.onchange = neutralPad;
byId('stopPad').onclick = async () => {
  neutralPad();
  displayFeedback(false);
  if (state === 'playing') pause();
  if (dual) {
    if (state === 'paused') home();
    padMode(false);
    await controller.disconnect();
  }
};
padButton.hidden = !usbAvailable;
byId('desktopTip').hidden=usbAvailable;
padButton.onclick = async () => {
  if (busyPad || state !== 'ready') return;
  busyPad = true;
  padButton.disabled = true;
  try {
    if (dual) {
      padMode(false);
      await controller.disconnect();
    } else if (await controller.connect()) {
      lastPacket = '';
      controller.read();
      padMode(true);
    }
  } catch (error) {
    console.error(error);
    await controller.disconnect();
    padMessage = 'error';
    updateHint();
  } finally {
    busyPad = false;
    padButton.disabled = false;
  }
};
window.addEventListener('pagehide', () => {
  neutralPad();
  void controller.disconnect();
});

function dailyChallenge() {
  const date = new Date().toISOString().slice(0, 10);
  if (today === date) return;
  today = date;
  sessionBest = 0;
  seed = Number(today.replaceAll('-', ''));
  byId('day').textContent = today.replaceAll('-', '.') + ' UTC';
  try {
    sessionBest = Number(localStorage.getItem(scoreKey())) || 0;
  } catch {}
  updateBest();
}

function updateBest() {
  byId('best').textContent = sessionBest
    ? tr('今日最佳  ', 'Daily best  ') + sessionBest.toLocaleString()
    : '';
}

function makeChart() {
  const random = randomStream(seed);
  const chart = [];
  // Fifteen 4/4 bars, with two introductory bars and a short final refrain.
  const patterns = [
    [0, 4, 8, 10, 12],
    [0, 2, 4, 8, 12],
    [0, 4, 6, 8, 12],
    [0, 4, 8, 12, 14],
  ];
  for (let bar = 0; bar < 15; bar++) {
    let offsets = [0, 4, 8, 12];
    if (bar >= 2 && bar !== 7 && bar !== 14) {
      offsets = patterns[Math.floor(random() * patterns.length)];
      if (bar >= 9 && bar % 2 === 1)
        offsets = random() < 0.5 ? [0, 2, 4, 8, 10, 12] : [0, 4, 6, 8, 12, 14];
    }
    if (bar >= 13) offsets = [0, 4, 8, 12];
    const pattern =
      bar === 0
        ? 'XXXX'
        : [1, 7, 13, 14].includes(bar)
        ? 'XXOO'
        : ['XOXOXX', 'OOXXOX', 'XOOXXO'][(seed + bar) % 3];
    for (const [index, offset] of offsets.entries()) {
      const tick = bar * 16 + offset;
      chart.push({
        tick,
        key: pattern[index],
        time: tick * 0.125,
        accent: offset % 4 !== 0,
      });
    }
  }
  return chart;
}

function resize() {
  width = game.clientWidth;
  height = game.clientHeight;
  const ratio = Math.min(devicePixelRatio || 1, 2);
  lane.width = Math.round(width * ratio);
  lane.height = Math.round(height * ratio);
  ctx.setTransform(ratio, 0, 0, ratio, 0, 0);
  drawSky(byId('sky'), width, height);
}

function setState(next) {
  state = game.dataset.state = next;
  if (next !== 'playing') neutralPad();
  byId('overlay').hidden = next !== 'paused' && next !== 'done';
  byId('result').hidden = next !== 'done';
  byId('pauseText').hidden = next !== 'paused';
  byId('again').textContent = next === 'done' ? tr('再来一次', 'Play again') : tr('继续挑战', 'Resume');
  if (next === 'ready') dailyChallenge();
}

async function start() {
  if (opening || busyPad) return;
  displayFeedback(false);
  opening = true;
  try {
    dailyChallenge();
    soundtrack ??= new Soundtrack();
    await soundtrack.audio.resume();
    soundtrack.mute(muted);
    notes = makeChart();
    swing = null;
    defeated = [];
    hurtAt = -10;
    perfectChain = blindHits = blindDelta = 0;
    soundtrack.start(seed, notes);
    stats = { perfect: 0, good: 0, miss: 0, extra: 0, combo: 0, max: 0, offset: 0 };
    nextNote = 0;
    popTime = pressTime = -1;

    lastCount = 0;
    judgeTime = -1000;
    judge.style.opacity = '0';
    byId('playHint').textContent = tr('跟着四声预备拍', 'Count in · four beats');
    refreshScore();
    setState('playing');
    clearInterval(scheduleId);
    scheduleId = setInterval(() => soundtrack.schedule(), 25);
    if (document.hidden) pause();
  } catch (err) {
    console.error(err);
    setState('ready');
    byId('best').textContent = tr(
      '音频启动失败，请点击开始重试',
      'Audio unavailable. Press Play to retry.'
    );
  } finally {
    opening = false;
  }
}

function pause() {
  if (state !== 'playing') return;
  clearInterval(scheduleId);
  soundtrack.audio.suspend();
  setState('paused');
}

async function resume() {
  if (opening || state !== 'paused') return;
  opening = true;
  try {
    await soundtrack.audio.resume();
    if (state === 'paused') {
      setState('playing');
      scheduleId = setInterval(() => soundtrack.schedule(), 25);
    }
  } finally {
    opening = false;
  }
}

function home() {
  clearInterval(scheduleId);
  soundtrack?.bus.disconnect();

  popTime = pressTime = -1;
  setState('ready');
}

function score() {
  return Math.max(
    0,
    Math.round((100000 * (stats.perfect + 0.65 * stats.good - 0.35 * stats.extra)) / notes.length)
  );
}

function refreshScore() {
  byId('score').textContent = String(score()).padStart(6, '0');
  byId('combo').textContent = stats.combo;
}

function feedback(label, detail, color) {
  judge.firstElementChild.textContent = label;
  judge.lastElementChild.textContent = detail;
  judge.firstElementChild.style.color = color;
  judgeTime = performance.now();
  judge.style.opacity = '1';
}

function burst(grade) {
  popTime = performance.now();
  popGrade = grade;
}
function miss(wrong = false) {
  if (!blind(notes[nextNote].time)) hurtAt = wrong ? -10 : performance.now() / 1000;
  perfectChain = 0;
  const hiddenNote = blind(notes[nextNote].time);
  stats.miss++;
  stats.combo = 0;
  nextNote++;
  if (!hiddenNote) {
    feedback('MISS', wrong ? tr('按错键', 'Wrong button') : tr('漏拍', 'Missed beat'), '#ff889c');
    refreshScore();
  }
}

function advance(time) {
  while (nextNote < notes.length && notes[nextNote].time < time - goodWindow) miss();
}

function strike(event, key = null) {
  if (dual && !key) return;
  const now = performance.now();
  const age = now - event.timeStamp;
  // Account for queued input and output latency without moving the music timeline.
  const time = audioTime() - (age > 0 && age < 150 ? age * 0.001 : 0);
  if (time >= duration || now - pressTime < 65) return;
  pressTime = now;
  pulseUntil = 0;
  advance(time);
  // Overlapping good windows on eighth notes belong to the nearer beat.
  const following = notes[nextNote + 1];
  if (following && time > (notes[nextNote].time + following.time) / 2) miss();
  const note = notes[nextNote];
  if (!note || time < note.time - goodWindow) {
    if (!blind(time)) {
      slash(key || note?.key);
      soundtrack.hit('empty', 0);
    }
    if (time >= 0 && note) {
      stats.extra++;
      perfectChain = 0;
      stats.combo = 0;
      if (!blind(time)) {
        feedback('EARLY', tr('抢拍', 'Too soon'), '#ff9f94');
        refreshScore();
      }
    }
    return;
  }
  if (dual && note.key !== key) {
    if (!blind(time)) {
      slash(key);
      soundtrack.hit('empty', 0);
    }
    miss(true);
    return;
  }
  const error = time - note.time;
  const grade = Math.abs(error) <= perfectWindow ? 'perfect' : 'good';
  stats[grade]++;
  stats.offset += error;
  stats.combo++;
  stats.max = Math.max(stats.max, stats.combo);
  nextNote++;
  perfectChain = grade === 'perfect' ? perfectChain + 1 : 0;
  if (blind(note.time)) {
    blindHits++;
    blindDelta += error;
    return;
  }
  if (dual && !blind(time)) {
    const strength = grade === 'good' ? 70 : Math.min(212, 145 + perfectChain * 7);
    impactSide = note.key === 'O' ? 'left' : 'right';
    const soft = Math.round(strength * 0.55);
    motors = impactSide === 'left' ? [strength, soft] : [soft, strength];
    pulseUntil = now + (grade === 'good' ? 58 : 92);
  }
  slash(note.key, grade);
  soundtrack.hit(grade, stats.combo, note.key === 'O');
  burst(grade);
  feedback(
    grade.toUpperCase(),
    (error >= 0 ? '+' : '−') + Math.abs(Math.round(error * 1000)) + ' ms',
    grade === 'perfect' ? '#fff491' : '#8afffa'
  );
  refreshScore();
}

function audioTime() {
  const audio = soundtrack.audio;
  const latency = Math.min(0.18, (audio.outputLatency || 0) + (audio.baseLatency || 0));
  return soundtrack.time - latency;
}

function finish() {
  clearInterval(scheduleId);
  const points = score();
  const isBest = points > sessionBest;
  if (isBest) {
    sessionBest = points;
    try {
      localStorage.setItem(scoreKey(), String(points));
    } catch {}
    updateBest();
  }
  newRecord = isBest;
  setState('done');
  renderResults();
  soundtrack.finish();
}
function renderResults() {
  const points = score();
  byId('record').textContent = newRecord
    ? tr('今日新纪录', 'New daily best')
    : tr('挑战完成', 'Challenge complete');
  byId('rank').textContent =
    points >= 95000 ? 'S' : points >= 85000 ? 'A' : points >= 70000 ? 'B' : points >= 50000 ? 'C' : 'D';
  byId('totalScore').textContent = points.toLocaleString();
  const hits = stats.perfect + stats.good;
  byId('summary').textContent =
    tr('命中率 ', 'Hit rate ') +
    ((100 * hits) / notes.length).toFixed(1) +
    tr('%　最高连击 ', '% · Best combo ') +
    stats.max;
  byId('grades').replaceChildren(
    ...['perfect', 'good', 'miss'].map((key) => {
      const box = document.createElement('div');
      box.textContent = key.toUpperCase();
      const number = document.createElement('strong');
      number.textContent = stats[key];
      box.append(number);
      return box;
    })
  );
  const offset = Math.round((1000 * stats.offset) / hits);
  const timing = !hits
    ? tr('怪物到达金线时挥棒', 'Swing at the gold line')
    : Math.abs(offset) < 8
    ? tr('节奏很准！', 'Right on beat!')
    : tr(
        '平均偏' + (offset > 0 ? '晚' : '早') + ' ' + Math.abs(offset) + ' ms',
        Math.abs(offset) + ' ms ' + (offset > 0 ? 'late' : 'early') + ' on average'
      );
  byId('timing').textContent =
    timing + (stats.extra ? tr('　抢拍 ' + stats.extra + ' 次', ' · Early taps ' + stats.extra) : '');
  byId('timing').textContent +=
    tr(' · 盲打 ', ' · Lights out ') +
    blindHits +
    '/4' +
    (blindHits ? ' (' + Math.round((1000 * blindDelta) / blindHits) + ' ms)' : '');
}

// All poses are sampled from elapsed time, independent of the music clock's rate.
const clamp01 = (t) => Math.min(1, Math.max(0, t));
const ease = (t) => 1 - (1 - clamp01(t)) ** 3;
let swing,
  defeated = [],
  hurtAt = -10;

function slash(key, grade) {
  const now = performance.now() / 1000;
  const hold = grade === 'perfect' ? 0.084 : grade ? 0.052 : 0;
  swing = { at: now, high: key === 'O', grade, release: 0.036 + hold };
  if (grade) defeated.push(swing);
}
function shape(color, ...points) {
  ctx.beginPath();
  ctx.moveTo(points[0], points[1]);
  for (let i = 2; i < points.length; i += 2) ctx.lineTo(points[i], points[i + 1]);
  ctx.closePath();
  ctx.fillStyle = color;
  ctx.fill();
}
function stroke(color, size, ...points) {
  ctx.beginPath();
  ctx.moveTo(points[0], points[1]);
  for (let i = 2; i < points.length; i += 2) ctx.lineTo(points[i], points[i + 1]);
  ctx.lineWidth = size;
  ctx.strokeStyle = color;
  ctx.stroke();
}
function oval(color, x, y, w, h) {
  ctx.fillStyle = color;
  ctx.beginPath();
  ctx.ellipse(x, y, w, h, 0, 0, Math.PI * 2);
  ctx.fill();
}

const paths = new Map();
function paint(fill, d, edge, weight = 1.3) {
  if (!paths.has(d)) paths.set(d, new Path2D(d));
  const path = paths.get(d);
  if (fill) {
    ctx.fillStyle = fill;
    ctx.fill(path);
  }
  if (edge) {
    ctx.strokeStyle = edge;
    ctx.lineWidth = weight;
    ctx.stroke(path);
  }
}
function shade(y1, y2, top, bottom) {
  const g = ctx.createLinearGradient(0, y1, 0, y2);
  g.addColorStop(0, top);
  g.addColorStop(1, bottom);
  return g;
}
function foxMask(t) {
  const ink = '#210f32',
    red = '#db3543';
  // A lacquered half-mask with two independent ear silhouettes.
  ctx.save();
  ctx.rotate(-0.07 + 0.03 * Math.sin(t * 5));
  paint(
    '#231534',
    'M-12 9 Q-17 7 -20 1 L-15 2 Q-19 -3 -16 -9 L-13 -7 Q-8 -18 6 -12 L14 -8 L13 6 L5 14Z',
    ink,
    2
  );
  paint('#5e3d78', 'M-14 -1 Q-14 -12 -3 -12 L-9 -8 L1 -11 L-9 -4 L-7 -7Z');
  paint('#ffcb68', 'M-14 -3 Q-8 -14 3 -12 L-5 -9 Z');
  paint(
    shade(-16, 12, '#fffdf2', '#efb290'),
    'M-8 -3 Q-13 -14 -11 -19 Q-5 -18 0 -10 Q5 -11 9 -9 L17 -17 Q19 -10 15 -3 Q18 2 15 6 L17 8 L9 13 Q-2 14 -8 8 L-11 8 L-8 4Z',
    ink,
    1.8
  );
  paint('#fff9de', 'M-6 -5 Q9 -16 15 -2 L12 2 L15 8 L9 11 L2 9 L-5 5Z');
  paint(
    red,
    'M-9 -15 Q-5 -14 -3 -9 L-7 -6Z M15 -13 L14 -5 L11 -8Z M-7 -4 L-1 -7 L4 -4 L0 -5Z M7 -8 L9 -5 L7 -2 L5 -5Z M10 -5 L13 -6 L14 -4Z'
  );
  paint(ink, 'M-6 -1 Q-1 -1 5 4 Q-4 6 -6 -1Z M10 3 L15 -1 Q15 4 10 4Z');
  paint('#ff9d23', 'M-3 1 L3 3 Q-2 4 -3 1Z M12 3 L14 1 L13 3Z');
  paint('#331535', 'M7 7 Q9 6 12 7 L10 9Z');
  paint(red, 'M-7 2 L0 6 L-7 5Z M-5 6 L1 8 L-1 9Z M14 5 L16 3 L15 6Z');
  paint(null, 'M6 10 Q9 11 10 8', ink, 0.65);
  oval('#ff714b', -10, 4, 2.6, 2.6);
  oval('#ffeb91', -10, 4, 1.6, 1.6);
  ctx.restore();
}
function uniform(t, hip, body, shoulder, thrust, gloveX, gloveY) {
  const ink = '#170f2b';
  ctx.lineJoin = 'round';
  ctx.lineCap = 'round';
  oval('#0c0922b0', hip * 0.4, 0.4, 32, 3.3);
  for (const side of [-1, 1]) {
    const knee = hip * 0.65 + side * 11 + 5;
    const ankle = side * 16;
    stroke(ink, 11, hip, -17, knee, -12, ankle, -3);
    stroke('#483560', 7, hip, -17, knee, -12, ankle, -3);
    stroke('#8c6286', 1.5, hip, -19, knee, -14, ankle + 2, -5);
    ctx.save();
    ctx.translate(ankle, -1);
    paint('#231832', 'M-4 -7 L4 -7 L5 -4 Q12 -4 10 0 L-5 0Z', ink);
    stroke('#f4a24a', 1.4, -4, -5, 4, -6);
    stroke('#98647a', 1, -4, -1, 9, -1);
    ctx.restore();
  }
  ctx.save();
  ctx.translate(hip, -21);
  paint(
    shade(-13, 10, '#574981', '#1d153e'),
    'M-6 -15 L12 -12 L10 -3 L16 7 L6 9 L1 3 L-4 9 L-21 6 Q-10 0 -6 -15Z',
    ink,
    2
  );
  paint('#9571a3', 'M-5 -10 L-13 4 L-5 1 L-8 5 L-1 3Z');
  paint('#281543', 'M-5 -12 L7 0 L11 -11 L5 -3Z');
  stroke('#ffca6c', 1.3, -6, -12, 5, -3, 11, -10);
  stroke('#c13342', 4, -8, -1, 10, -2);
  stroke('#ffb04e', 1, -9, 0, 10, -1);
  oval('#ffe17c', 3, -1, 2, 2);
  for (let i = 0; i < 3; i++) {
    ctx.save();
    ctx.translate(-9 - i * 1.6, 1 + i * 2.6);
    paint('#56365a', 'M-4 0 L4 -1 L4 2 L-6 3Z', ink, 0.6);
    stroke('#f8ac55', 0.7, -5, 2, 3, 1);
    ctx.restore();
  }
  ctx.restore();
  // Wind lifts the ribbons at different rates.
  for (let j = 0; j < 2; j++) {
    const ribbon = new Path2D();
    const edge = [];
    for (let i = 0; i <= 22; i++) {
      const v = i / 22;
      const x = body - 7 - v * (45 + thrust * 10 + j * 9);
      const y = shoulder + 2 + Math.sin(v * 6.4 - t * 6 + j) * 5 * v + (j ? 6 : -11) * v;
      const w = (j ? 2.6 : 4) * (1 - v * 0.85);
      if (i === 0) ribbon.moveTo(x, y - w);
      else ribbon.lineTo(x, y - w);
      edge.push([x, y + w]);
    }
    for (const p of edge.reverse()) ribbon.lineTo(...p);
    ribbon.closePath();
    ctx.fillStyle = j ? '#ff7046' : '#ed224b';
    ctx.fill(ribbon);
    ctx.lineWidth = 0.9;
    ctx.strokeStyle = j ? '#ba263f' : '#ff9461';
    ctx.stroke(ribbon);
  }
  ctx.save();
  ctx.translate(body - 1, shoulder - 13);
  foxMask(t);
  paint('#ae163c', 'M-14 8 Q-3 14 12 10 L9 16 L-8 17 L-15 13Z', ink);
  paint('#fc3946', 'M-13 9 Q-5 13 11 11 Q1 16 -12 13Z');
  stroke('#ff9761', 1, -13, 9, -6, 11, 3, 12);
  ctx.restore();
  stroke(ink, 9, body - 5, shoulder + 4, gloveX - 9, gloveY + 5, gloveX, gloveY);
  stroke('#594478', 6, body - 5, shoulder + 3, gloveX - 9, gloveY + 4, gloveX, gloveY);
  stroke('#edab5f', 1.7, gloveX - 9, gloveY + 1, gloveX - 6, gloveY + 6);
  ctx.save();
  ctx.translate(body - 6, shoulder + 5);
  paint('#312650', 'M-6 -1 Q-4 -7 3 -5 L8 1 L-5 5Z', ink);
  stroke('#ffb05b', 1.4, -5, 2, 6, -1);
  stroke('#996498', 1, -4, -1, 3, -3);
  ctx.restore();
}
function batter(t, now, lead) {
  const ink = '#100c25';
  const nextHigh = state === 'playing' && notes[nextNote]?.key === 'O';
  const age = swing ? now - swing.at : 1;
  const releaseAge = age - (swing?.release ?? 0);
  const returnToReady = ease((releaseAge - 0.077) / 0.12);
  const attacking = age < 0.32 && returnToReady < 1;
  const high = attacking ? swing.high : nextHigh;
  const direction = high ? 1 : -1;
  const prep = clamp01(1 - lead / 0.19);
  const travel = ease(age / 0.036);
  const follow = ease(releaseAge / 0.083);
  const drive = attacking ? 1 - returnToReady : 0;
  const wind = attacking ? (1 - travel) * drive : prep;
  const contact = attacking ? travel * drive : 0;
  const turn = direction * (follow * contact - wind);
  if (swing?.grade && releaseAge < 0) t -= Math.max(0, age - 0.036);
  const hurt = (1 - clamp01((now - hurtAt) / 0.22)) ** 2;
  const hip = contact * 6 + turn * 3 - hurt * 5;
  const body = hip + 3 + turn * 6;
  const shoulder = -34 + Math.sin(t * 4 * Math.PI) * 1.1 + contact * 2;
  const gloveX = body + 8 + contact * 2 + turn * 5;
  const gloveY = shoulder + 6 + (high ? -4 : 5) * (contact + wind);
  const restX = gloveX + 34;
  const restY = gloveY - 31;
  const strikeY = high ? -37 : -18;
  // Project a waist-high sweep across the body. The barrel crosses the gate at contact.
  const tipX = restX * (1 - contact - wind) + (contact + wind) * 52 + turn * (turn < 0 ? 94 : 33);
  const tipY =
    restY * (1 - contact - wind) + strikeY * (contact + wind) + turn * (turn < 0 && !high ? 31 : 9);
  const dx = tipX - gloveX,
    dy = tipY - gloveY;
  const angle = Math.atan2(dy, dx);
  const length = Math.hypot(dx, dy);
  const behind = tipX < body + 12;
  if (attacking && !quietMotion) {
    ctx.save();
    ctx.globalAlpha = 0.76 * drive;
    for (let j = 0; j < 3; j++) {
      const start = high ? -26 : 85;
      const y = strikeY + j * 3 - 3;
      ctx.beginPath();
      ctx.moveTo(start, y - direction * 8);
      ctx.quadraticCurveTo((tipX + start) / 2, y + 5, tipX, tipY + j * 3 - 3);
      ctx.lineWidth = 2.5 - j * 0.65;
      ctx.strokeStyle = j === 0 ? (high ? '#ff6338' : '#39cfff') : '#fff3c0';
      ctx.stroke();
    }
    ctx.restore();
  }
  // Draw the trail behind the mask, and swap bat depth as it crosses the shoulder.
  if (!behind) uniform(t, hip, body, shoulder, contact, gloveX, gloveY);
  ctx.save();
  ctx.translate(gloveX, gloveY);
  ctx.rotate(angle);
  ctx.scale(Math.max(0.18, length / 47), 1 + turn * 0.34);
  paint(
    shade(-5, 5, '#fff1b9', '#b95b23'),
    'M-10 -2 L7 -2 Q18 -2 26 -5 L41 -5 Q48 -5 48 0 Q48 5 41 5 L26 5 Q17 2 7 2 L-10 2Z',
    ink,
    1.7
  );
  paint('#ffdb8c', 'M12 -1 L27 -4 L42 -4 Q46 -4 46 -1 L28 -2Z');
  stroke('#9e5029', 0.75, 25, 2, 33, 1, 40, 2);
  stroke('#fff0b0', 1, 28, -3, 42, -3);
  stroke('#ad2c3d', 3, 37, -4, 37, 4);
  stroke('#b02a45', 1, 33, -4, 33, 4);
  stroke('#3f284c', 3.2, -10, 0, 8, 0);
  for (let k = -9; k <= 7; k += 3) stroke('#db5970', 1, k, -1.6, k + 1, 1.6);
  oval(ink, -11, 0, 2.5, 4);
  oval('#ffc552', -11, 0, 1.5, 3);
  oval('#21132e', -1, 0, 5, 4);
  stroke('#a07aa3', 1.5, -4, -2, 1, -2);
  ctx.restore();
  if (behind) uniform(t, hip, body, shoulder, contact, gloveX, gloveY);
}

function creature(x, y, high, t, spin = 0, flash = false) {
  const ink = '#1c1032';
  const main = high ? '#ff4940' : '#26ceff';
  const rim = high ? '#ffdfb0' : '#c4ffff';
  const shadow = high ? '#ac1932' : '#2551c9';
  ctx.save();
  ctx.translate(x, y);
  ctx.rotate(spin);
  ctx.scale(0.85 / 0.9, 0.85 / 0.9);
  ctx.lineJoin = 'round';
  ctx.lineCap = 'round';
  for (const side of [-1, 1]) {
    ctx.save();
    ctx.scale(side, 1);
    if (high) {
      ctx.translate(10, -2);
      ctx.rotate(Math.sin(t * 16) * 0.44);
      paint(shadow, 'M-1 -3 Q5 -14 18 -12 Q12 -6 14 0 Q8 -2 6 5 L-1 4Z', ink, 1.7);
      paint(main, 'M0 -3 Q4 -12 16 -11 Q9 -10 6 1 L5 -5 L2 3Z');
      stroke(rim, 1, 1, -4, 7, -10, 14, -11);
    } else {
      ctx.translate(8, 9);
      ctx.rotate(0.32 * Math.sin(t * 18));
      oval(ink, 0, 2, 6, 4);
      oval(shadow, -1, 2, 4, 2.4);
    }
    ctx.restore();
  }
  const squash = high ? 1 : 1 + 0.065 * Math.sin(t * 17);
  ctx.scale(1 / squash, squash);
  ctx.shadowColor = main;
  ctx.shadowBlur = 9;
  paint(
    flash ? '#fff' : shade(-10, 11, main, shadow),
    'M-14 4 Q-17 -4 -10 -9 Q0 -17 11 -8 Q16 -3 14 5 Q10 14 0 13 Q-10 14 -14 4Z',
    ink,
    1.7
  );
  ctx.shadowBlur = 0;
  paint(rim, 'M-11 -6 Q-6 -14 5 -10 L-1 -9 L-4 -6 L-5 -8Z');
  paint(ink, 'M-14 -2 Q-11 -6 -3 -3 Q9 -7 10 0 Q10 10 -3 9 Q-15 9 -14 -2Z');
  paint(rim, 'M-12 -2 L-5 2 Q-12 6 -12 -2Z M-1 2 L7 -2 Q6 6 -1 2Z');
  paint('#eee6ff', 'M-6 6 L-3 6 L-4 8Z M0 6 L3 5 L2 8Z');
  oval('#fff', 6, -7, 2, 1.4);
  if (high) {
    paint('#ffe097', 'M-9 -9 L-11 -16 L-5 -11Z M6 -11 L12 -16 L10 -8Z', ink, 1);
  } else {
    paint(main, 'M-3 -12 Q-1 -20 7 -17 L3 -14 L10 -15 L5 -11Z', ink, 1);
  }
  if (dual && !spin) {
    ctx.translate(0, 4);
    ctx.scale(1 / 0.85, 1 / 0.85);
    ctx.fillStyle = ink;
    ctx.beginPath();
    ctx.roundRect(-11, -36, 22, 16, 5);
    ctx.fill();
    ctx.fillStyle = rim;
    ctx.font = '900 12px Arial';
    ctx.textAlign = 'center';
    ctx.fillText(high ? 'L2' : 'R2', 0, -24);
  }
  ctx.restore();
}
function battle(nowMs, time) {
  const now = nowMs / 1000;
  ctx.clearRect(0, 0, width, height);
  if (state === 'paused' || state === 'done') return;
  const ready = state === 'ready';
  const dark = !ready && time >= 27.855;
  const baseUnit = 0.8 * Math.min(height / (ready ? 257 : 206), width / 218);
  const unit = baseUnit * 0.9;
  const ground = height * (ready ? 0.656 : 0.745);
  const hero = width * 0.185;
  const age = nowMs - popTime;
  const power =
    quietMotion || age < 0 || popTime < 0
      ? 0
      : (1 - clamp01(age / 155)) ** 2 * (popGrade === 'perfect' ? 5.8 : 3.2);
  ctx.save();
  ctx.translate(-power * Math.cos(age * 0.12), power * Math.sin(age * 0.16) * 0.65);
  if (dark) {
    ctx.fillStyle = '#09051ef5';
    ctx.fillRect(0, 0, width, height);
    ctx.restore();
    return;
  }
  ctx.translate(hero, ground);
  ctx.scale(unit, unit);
  const span = width / unit;
  ctx.fillStyle = '#150d2c';
  ctx.fillRect(-span, 0, 2 * span, 7);
  stroke('#ff9c64', 1.6, -span, 0, span, 0);
  stroke('#733974', 1, -span, 6, span, 6);
  for (let x = -span; x < span; x += 19) stroke('#40224b', 1, x, 1, x - 3, 6);
  // Light gate meets the monster's centre at the audible beat.
  const pulse = quietMotion ? 0 : Math.exp(-8 * (((time % 0.5) + 0.5) % 0.5));
  ctx.fillStyle = '#ffe79c24';
  ctx.fillRect(42, -68, 16, 68);
  stroke('#ffeeb5aa', 1, 50, -65, 50, 0);
  shape('#fff49c', 45, -71, 55, -71, 50, -65 + pulse * 2);
  oval('#fff397', 50, 0, 8 + 4 * pulse, 1.6);
  // Keep approach velocity independent of the hero's new position.
  const speed = Math.max(134 * baseUnit, (width * 0.7 - 50 * baseUnit) / 1.55) / unit;
  function approach(dt, high) {
    const x = 50 + dt * speed;
    const jump = dt > 0 && dt < 0.5 ? Math.sin(dt * Math.PI * 2) : 0;
    const y = high ? -37 - 13 * Math.sin(dt * 7) : -18 - 13 * jump;
    oval('#0d09238c', x, -1, 12, 1.6);
    creature(x, y, high, time);
  }
  if (ready) {
    approach(0.2 + 0.03 * Math.sin(time * 4), false);
    approach(Math.min(0.68, (span * 0.7 - 35) / speed) + 0.03 * Math.cos(time * 3), true);
  } else {
    for (let i = nextNote; i < notes.length; i++) {
      const note = notes[i],
        dt = note.time - time;
      if (50 + dt * speed > span * 0.815 + 32) break;
      if (!blind(note.time)) approach(dt, note.key === 'O');
    }
  }
  batter(time, now, ready ? 1 : (notes[nextNote]?.time ?? Infinity) - time);
  defeated = defeated.filter((hit) => now - hit.at < 0.53);
  for (const hit of defeated) {
    const age = now - hit.at;

    const t = clamp01((age - hit.release) / (hit.high ? 0.34 : 0.41));
    const y = hit.high ? -37 : -18;
    if (!quietMotion && t < 1) {
      const squeeze = 0.26 * (1 - ease(t * 5)) * ease(age / 0.036);
      // Clear the next approach lane quickly, then exaggerate depth.
      const depth = hit.high ? 1 + 4.6 * t * t : 1 / (1 + 6 * t);
      const dx = hit.high ? (span * 0.815 - 50) * (1.24 * t) : -(span * 0.185 + 34) * ease(t) * 0.82;
      const dy = hit.high
        ? -71 * Math.sin(t * Math.PI) + 8 * t
        : -75 * ease(t) - 12 * Math.sin(t * Math.PI);
      ctx.save();
      if (!hit.high && t > 0) ctx.globalCompositeOperation = 'destination-over';
      ctx.translate(50 + dx, y + dy);
      ctx.globalAlpha = 1 - clamp01((t - 0.72) / 0.28);
      ctx.scale(depth * (1 - squeeze), depth * (1 + squeeze * 0.5));
      creature(
        0,
        0,
        hit.high,
        time - Math.min(age, hit.release),
        0.001 + (hit.high ? -4 : 6) * t,
        age < 0.052
      );
      ctx.restore();
      if (t === 0) {
        const x = 48;
        shape(
          '#ffdf57',
          x - 12,
          y - 2,
          x - 4,
          y - 4,
          x - 5,
          y - 13,
          x + 2,
          y - 6,
          x + 9,
          y - 9,
          x + 5,
          y - 1,
          x + 12,
          y + 3,
          x + 3,
          y + 4,
          x + 1,
          y + 12,
          x - 3,
          y + 4,
          x - 10,
          y + 7,
          x - 6,
          y
        );
        oval('#fffce6', x, y, 5, 5);
      }
    }
    const f = clamp01((Math.max(0, age - hit.release) + Math.min(age, 0.038)) / 0.22);
    ctx.globalAlpha = 1 - f;
    ctx.beginPath();
    ctx.arc(50, y, 9 + 23 * ease(f), 0, Math.PI * 2);
    ctx.strokeStyle = '#fff6ab';
    ctx.lineWidth = 2 * (1 - f);
    ctx.stroke();
    if (!quietMotion)
      for (let j = 0; j < 16; j++) {
        const a = j * 2.4;
        const distance = 10 + ease(f) * (16 + (j % 6) * 4);
        const x = Math.cos(a),
          dy = Math.sin(a);
        stroke(
          j % 2 ? '#ffd545' : '#fff',
          1.5,
          50 + x * distance,
          y + dy * distance,
          50 + x * (distance + 8),
          y + dy * (distance + 8)
        );
      }
    ctx.globalAlpha = 1;
  }
  ctx.restore();
}
function frame(now) {
  padFrame(now);
  let time = quietMotion ? 0 : now / 1000;
  if (state === 'playing') {
    time = audioTime();
    advance(time);
    const count = Math.ceil(-time * 2);
    if (count > 0 && count <= 4 && count !== lastCount) {
      lastCount = count;
      feedback(count, '', '#fff5cb');
    }
    if (time >= 0 && lastCount !== -1) {
      lastCount = -1;
    }
    if (time >= 0) {
      const hint =
        time >= 28
          ? tr('熄灯 · 重复四拍', 'Lights out · Repeat four beats')
          : time >= 26
          ? dual
            ? tr('记住 右右左左 · 下一组熄灯', 'R2 R2 L2 L2 · Remember!')
            : tr('记住这四拍 · 下一组熄灯', 'Remember these four beats')
          : dual
          ? tr('蓝 R2 打远　红 L2 打近', 'Blue R2 · Red L2')
          : tr('怪物到达金线时挥棒', 'Swing at the gold line');
      if (byId('playHint').textContent !== hint) byId('playHint').textContent = hint;
    }
    const age = (now - judgeTime) / 1000;
    const impact = popTime < 0 ? 1 : Math.min(1, Math.max(0, (now - popTime) / 170));
    const bump = quietMotion ? 0 : Math.sin(impact * Math.PI) * (1 - impact) * 0.25;
    byId('combo').style.transform = 'scale(' + (1 + bump) + ')';
    if (age >= 0) {
      judge.style.opacity = Math.max(0, Math.min(1, (0.46 - age) * 7));
      judge.style.transform = quietMotion
        ? 'translateX(-50%)'
        : 'translate(-50%,' +
          -age * Math.min(32, height * 0.037) +
          'px) scale(' +
          (1 + 0.22 * Math.exp(-age * 23)) +
          ')';
    }
    byId('timer').textContent = Math.min(duration, Math.max(0, duration - time)).toFixed(1);
    byId('progress').firstElementChild.style.transform = 'scaleX(' + Math.max(0, time / duration) + ')';
    if (time >= duration) finish();
  }
  if (state === 'playing' && time >= 27.855) judge.style.opacity = '0';
  battle(now, time);
  requestAnimationFrame(frame);
}

byId('play').onclick = start;
byId('pause').onclick = pause;
byId('home').onclick = home;
byId('again').onclick = () => (state === 'paused' ? resume() : start());
byId('motion').setAttribute('aria-pressed', String(quietMotion));
byId('motion').onclick = () => {
  quietMotion = !quietMotion;

  byId('motion').setAttribute('aria-pressed', String(quietMotion));
};
byId('sound').onclick = () => {
  muted = !muted;
  soundtrack?.mute(muted);
  byId('sound').setAttribute('aria-pressed', String(muted));
};
game.addEventListener('pointerdown', (event) => {
  if (state === 'playing' && event.button === 0 && !event.target.closest('button,#feedbackBox')) {
    event.preventDefault();
    strike(event);
  }
});
document.addEventListener('keydown', (event) => {
  if (event.code === 'Escape' && !optionsBox.hidden) {
    displayFeedback(false);
    return;
  }
  if (event.target.matches('input') && !optionsBox.hidden) return;
  if (event.code === 'Escape') {
    if (!event.repeat && state === 'playing') pause();
    return;
  }
  if (event.code !== 'Space' || event.altKey || event.ctrlKey || event.metaKey) return;
  event.preventDefault();
  if (event.repeat) return;
  if (state === 'playing') strike(event);
  else if (state === 'paused') resume();
  else start();
});
document.addEventListener('visibilitychange', () => {
  if (document.hidden) pause();
});
window.addEventListener('blur', pause);
window.addEventListener('resize', resize);
drawTitle();
dailyChallenge();
applyLanguage();
window.addEventListener('pageshow', () => {
  loadLanguage();
  applyLanguage();
});
resize();
requestAnimationFrame(frame);
