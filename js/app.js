/*
 * RK-717 — logika uređaja (ponašanje tipki, padova, zaslona, banaka, sempliranja).
 */
(() => {
  const $ = (s, r = document) => r.querySelector(s);
  const $$ = (s, r = document) => [...r.querySelectorAll(s)];

  // ---------------- konfiguracija ----------------
  const INTERNAL_SEC = 32;             // interna memorija (banke A+B): ~32 s HI-FI MONO
  const SEC_PER_MB = 1048576 / 88200;  // kartica: 16-bit/44.1 kHz mono ≈ 11.9 s po MB
  const CARD_SIZES = [8, 16, 32, 64, 128];
  const BPM_MIN = 40, BPM_MAX = 250;

  const engine = new RK.Engine();
  const seg = new RK.SevenSeg($('#seg'), 3);
  const face = $('#face');

  // ---------------- stanje ----------------
  const S = {
    power: false,
    bank: 'A', lastInt: 'A', lastCard: 'C',
    cur: 0,
    samples: {},        // 'A0' -> {meta, L, R, id}
    cfg: {},            // 'A0' -> {gate, loop, reverse, markStart, markEnd, markOn, bpm}
    rec: { quality: 'hifi', stereo: true },
    mode: 'normal',     // normal | recStandby | recArmed | recording | del | delSel | mark
    recTarget: null, recStart: 0,
    delTarget: null,
    markTmp: null,
    fx: null, hold: false, source: false,
    volume: 0.7, ctl: 0.5,
    card: { inserted: false, capacityMB: 64 },
    bpmGlobal: 120,
    playing: new Map(), // key -> {latched, down}
    pos: {},            // key -> trenutna pozicija (uzorak)
    flash: null, flashUntil: 0,
    ctlShowUntil: 0,
    indOverrideUntil: 0,
    remainHeld: false,
    inputOpen: false, inputDevice: '', monitor: false,
    midiBase: 60,
    taps: [],
    version: 0,
  };

  const key = (pad, bank = S.bank) => bank + pad;
  const isCardBank = (b) => b === 'C' || b === 'D';
  const cfgOf = (k) => (S.cfg[k] = S.cfg[k] || { gate: false, loop: false, reverse: false, markStart: null, markEnd: null, markOn: false, bpm: null });

  // ---------------- memorija ----------------
  function capacitySec(card) {
    return card ? (S.card.inserted ? S.card.capacityMB * SEC_PER_MB : 0) : INTERNAL_SEC;
  }
  function usedSec(card) {
    let u = 0;
    for (const [k, s] of Object.entries(S.samples)) {
      if (isCardBank(k[0]) === card) u += RK.Quality.cost(s.L.length, s.meta.sr, s.meta.quality, !!s.R);
    }
    return u;
  }
  function remainSec(card = isCardBank(S.bank), quality = S.rec.quality, stereo = S.rec.stereo) {
    const free = Math.max(0, capacitySec(card) - usedSec(card));
    return free * RK.Quality.FACTOR[quality] / (stereo ? 2 : 1);
  }

  // ---------------- pohrana ----------------
  let saveTimer = null;
  function saveSettings() {
    clearTimeout(saveTimer);
    saveTimer = setTimeout(() => {
      RK.Storage.set('settings', {
        bank: S.bank, lastInt: S.lastInt, lastCard: S.lastCard, cur: S.cur,
        rec: S.rec, volume: S.volume, ctl: S.ctl, card: S.card, bpmGlobal: S.bpmGlobal,
        inputDevice: S.inputDevice, monitor: S.monitor, midiBase: S.midiBase,
      }).catch(() => {});
      RK.Storage.set('cfg', S.cfg).catch(() => {});
    }, 300);
  }

  async function loadAll() {
    try {
      const st = await RK.Storage.get('settings');
      if (st) Object.assign(S, st, { rec: Object.assign(S.rec, st.rec || {}), card: Object.assign(S.card, st.card || {}) });
      S.cfg = (await RK.Storage.get('cfg')) || {};
      for (const k of await RK.Storage.keys()) {
        const s = await RK.Storage.loadSample(k);
        if (s) S.samples[k] = s;
      }
    } catch (e) { console.warn('Pohrana nije dostupna', e); }
  }

  function pushSample(k) {
    const s = S.samples[k];
    if (!s || !engine.ready) return;
    s.id = k + ':' + (++S.version);
    engine.loadSample(s.id, s.L, s.R);
  }

  async function storeSample(k, smp) {
    if (S.samples[k] && engine.ready) engine.deleteSample(S.samples[k].id);
    S.samples[k] = smp;
    pushSample(k);
    try { await RK.Storage.saveSample(k, smp); } catch (e) { flash('Err'); console.error(e); }
  }

  async function removeSample(k) {
    const s = S.samples[k];
    if (!s) return;
    if (engine.ready) engine.deleteSample(s.id);
    S.playing.delete(k);
    delete S.samples[k];
    const c = cfgOf(k);
    c.markStart = c.markEnd = null; c.markOn = false; c.bpm = null;
    saveSettings();
    try { await RK.Storage.deleteSample(k); } catch (e) { /* */ }
  }

  // ---------------- BPM ----------------
  function guessBpm(len, sr) {
    const sec = len / sr;
    if (sec < 0.3) return null;
    for (let beats = 1; beats <= 256; beats *= 2) {
      const b = 60 * beats / sec;
      if (b >= 80 && b < 160) return Math.round(b * 10) / 10;
    }
    return null;
  }
  function curBpm() {
    const k = key(S.cur);
    const c = S.cfg[k];
    if (S.samples[k] && c && c.bpm) return c.bpm;
    return S.bpmGlobal;
  }
  function setCurBpm(b) {
    b = Math.max(BPM_MIN, Math.min(BPM_MAX, Math.round(b * 10) / 10));
    const k = key(S.cur);
    if (S.samples[k]) cfgOf(k).bpm = b; else S.bpmGlobal = b;
    saveSettings();
  }
  function fmtBpm(b) {
    if (b == null) return '---';
    if (b >= 100) return String(Math.round(b));
    return (Math.round(b * 10) / 10).toFixed(1);
  }

  // ---------------- zaslon ----------------
  function flash(text, ms = 900) { S.flash = text; S.flashUntil = performance.now() + ms; render(); }

  function displayText(now) {
    if (S.flash && now < S.flashUntil) return S.flash;
    if (S.mode === 'recording') {
      const t = (now - S.recStart) / 1000;
      return t < 10 ? t.toFixed(1) : String(Math.min(999, Math.floor(t)));
    }
    if (S.remainHeld || S.mode === 'recStandby' || S.mode === 'recArmed') {
      const r = remainSec();
      return r < 10 ? r.toFixed(1) : String(Math.min(999, Math.floor(r)));
    }
    if (now < S.ctlShowUntil) return ctlText();
    if (S.mode === 'del' || S.mode === 'delSel') return 'dEL';
    if (S.fx === 'time') return fmtBpm(curBpm() * Math.pow(2, (S.ctl - 0.5) * 2));
    return fmtBpm(curBpm());
  }

  function ctlText() {
    const c = S.ctl;
    if (S.mode === 'recStandby' || S.mode === 'recArmed' || S.mode === 'recording') return String(Math.round(c * 99));
    switch (S.fx) {
      case 'pitch': { const s = Math.round((c - 0.5) * 24); return s > 0 ? ' ' + s : String(s); }
      case 'time': return fmtBpm(curBpm() * Math.pow(2, (c - 0.5) * 2));
      default: return String(Math.round(c * 99));
    }
  }

  function render() {
    const now = performance.now();
    face.classList.toggle('off', !S.power);
    $('#powerSwitch').classList.toggle('on', S.power);
    seg.show(S.power ? displayText(now) : '   ');

    // banke
    $$('.bl').forEach((el) => {
      el.classList.toggle('on', S.power && el.dataset.bank === S.bank);
    });

    // indikatori
    const k = key(S.cur);
    const smp = S.samples[k];
    const c = cfgOf(k);
    const recView = S.mode.startsWith('rec') || now < S.indOverrideUntil || !smp;
    const q = recView ? S.rec.quality : smp.meta.quality;
    const st = recView ? S.rec.stereo : !!smp.R;
    const ind = {
      hifi: q === 'hifi', standard: q === 'standard', lofi1: q === 'lofi1', lofi2: q === 'lofi2',
      mono: !st, stereo: st, trigger: !c.gate, gate: c.gate,
      loop: c.loop, oneshot: !c.loop, normal: !c.reverse, reverse: c.reverse,
    };
    $$('[data-ind]').forEach((el) => el.classList.toggle('on', S.power && ind[el.dataset.ind]));

    // tipke efekata
    $$('.fx').forEach((el) => el.classList.toggle('on', S.power && S.fx === el.dataset.fx));
    $('#btnHold').classList.toggle('on', S.power && S.hold);
    $('#btnSource').classList.toggle('on', S.power && S.source);

    const recBtn = $('#btnRec');
    recBtn.classList.toggle('on', S.power && S.mode === 'recording');
    recBtn.classList.toggle('blink', S.power && (S.mode === 'recStandby' || S.mode === 'recArmed'));
    const delBtn = $('#btnDel');
    delBtn.classList.toggle('blink', S.power && S.mode === 'del');
    delBtn.classList.toggle('on', S.power && S.mode === 'delSel');
    const markBtn = $('#btnMark');
    markBtn.classList.toggle('blink', S.power && S.mode === 'mark');
    markBtn.classList.toggle('on', S.power && S.mode !== 'mark' && !!smp && c.markOn);
    $('#btnRemain').classList.toggle('on', S.power && S.remainHeld);

    // padovi
    $$('.pad').forEach((el) => {
      const p = +el.dataset.pad, kk = key(p);
      const has = !!S.samples[kk];
      el.classList.toggle('has', has);
      let blink = false, sel = false;
      if (S.power) {
        if (S.mode === 'recStandby') blink = !has;
        if ((S.mode === 'recArmed' || S.mode === 'recording') && S.recTarget === kk) sel = true;
        if (S.mode === 'del') blink = has;
        if (S.mode === 'delSel' && S.delTarget === kk) blink = true;
      }
      el.classList.toggle('blink', blink);
      el.classList.toggle('sel', sel);
      el.classList.toggle('on', S.power && S.playing.has(kk));
    });
    $('#cardSlot').classList.toggle('in', S.card.inserted);
    $('.mic').classList.toggle('on', S.power && S.inputOpen);
  }

  // TAP tipka trepće u ritmu
  let beatPhase = 0, lastFrame = performance.now();
  function frame(t) {
    const dt = (t - lastFrame) / 1000; lastFrame = t;
    if (S.power) {
      let bpm = curBpm();
      if (S.fx === 'time') bpm *= Math.pow(2, (S.ctl - 0.5) * 2);
      beatPhase = (beatPhase + dt * bpm / 60) % 1;
      $('#btnTap').classList.toggle('beat', beatPhase < 0.15);
      if (S.mode === 'recording' && (t - S.recStart) / 1000 >= S.recLimit) stopRecording();
    } else $('#btnTap').classList.remove('beat');
    render();
    requestAnimationFrame(frame);
  }

  // ---------------- napajanje ----------------
  let powering = null;
  function powerOn() {
    if (S.power) return Promise.resolve();
    if (!powering) powering = doPowerOn().finally(() => { powering = null; });
    return powering;
  }
  async function doPowerOn() {
    try {
      await engine.init();
    } catch (e) {
      console.error(e);
      alert('Audio se ne može pokrenuti: ' + e.message);
      return;
    }
    S.power = true;
    for (const k of Object.keys(S.samples)) pushSample(k);
    engine.setVolume(S.volume * S.volume * 1.4);
    engine.setCtl(S.ctl);
    engine.setFx(S.fx);
    engine.setMonitor(S.monitor);
    engine.setSource(S.source);
    applyInGain();
    if (!S.midiInit) {
      S.midiInit = true;
      engine.initMidi(onMidi).then((names) => { S.midiNames = names; });
    }
    flash(' On', 600);
  }

  async function powerOff() {
    S.power = false;
    engine.stopAll();
    if (S.mode === 'recording') engine.recStop();
    S.mode = 'normal';
    S.playing.clear();
    S.hold = false; S.fx = null; S.source = false;
    engine.setFx(null); engine.setSource(false);
    await engine.closeInput(); S.inputOpen = false;
    await engine.suspend();
  }

  // ---------------- ulaz ----------------
  async function ensureInput() {
    if (S.inputOpen) return true;
    try {
      const label = await engine.openInput(S.inputDevice);
      S.inputOpen = true;
      S.inputLabel = label;
      return true;
    } catch (e) {
      console.warn(e);
      flash('no', 1200);
      return false;
    }
  }
  function applyInGain() {
    // REC LEVEL: 0.25x … 4x (sredina = 1x)
    engine.setInGain(Math.pow(4, S.ctl * 2 - 1));
  }

  // ---------------- reprodukcija ----------------
  function startPad(p) {
    const k = key(p);
    const s = S.samples[k];
    if (!s) return false;
    const c = cfgOf(k);
    let start = 0, end = s.L.length;
    if (c.markOn && c.markStart != null && c.markEnd != null) { start = c.markStart; end = c.markEnd; }
    engine.play(k, s.id, { start, end, loop: c.loop, reverse: c.reverse });
    S.playing.set(k, { latched: S.hold, down: true });
    return true;
  }
  function stopKey(k) { engine.stop(k); S.playing.delete(k); }

  function padDown(p) {
    if (!S.power) { powerOn(); return; }
    const k = key(p);
    switch (S.mode) {
      case 'recStandby':
      case 'recArmed':
        if (S.samples[k]) { flash('dEL'); return; }
        S.recTarget = k; S.cur = p; S.mode = 'recArmed';
        return;
      case 'recording': return;
      case 'del':
      case 'delSel':
        if (!S.samples[k]) return;
        S.delTarget = k; S.cur = p; S.mode = 'delSel';
        return;
    }
    S.cur = p;
    if (S.remainHeld) { saveSettings(); return; } // CURRENT PAD: odabir bez zvuka
    const c = cfgOf(k);
    if (!S.samples[k]) return;
    const pl = S.playing.get(k);
    if (pl) {
      if (!c.gate && c.loop) { stopKey(k); return; }   // trigger + loop: drugi pritisak zaustavlja
      if (c.gate && pl.latched) { stopKey(k); return; } // zadržani gate pad
    }
    startPad(p);
    saveSettings();
  }

  function padUp(p) {
    const k = key(p);
    const pl = S.playing.get(k);
    if (!pl) return;
    pl.down = false;
    const c = cfgOf(k);
    if (c.gate && !pl.latched && !S.hold) stopKey(k);
  }

  // ---------------- sempliranje ----------------
  async function recButton() {
    if (!S.power) return powerOn();
    switch (S.mode) {
      case 'normal':
      case 'mark':
        S.mode = 'normal';
        if (remainSec() < 0.1) { flash('FUL', 1200); return; }
        if (!(await ensureInput())) return;
        S.mode = 'recStandby';
        S.recTarget = null;
        engine.setMonitor(true);
        applyInGain();
        break;
      case 'recStandby':
        exitRec();
        break;
      case 'recArmed':
        S.recLimit = remainSec();
        S.mode = 'recording';
        S.recStart = performance.now();
        engine.recStart();
        break;
      case 'recording':
        stopRecording();
        break;
      default:
        break;
    }
  }

  function exitRec() {
    S.mode = 'normal'; S.recTarget = null;
    engine.setMonitor(S.monitor);
  }

  function stopRecording() {
    if (S.mode !== 'recording') return;
    S.mode = 'processing';
    engine.recStop();
  }

  engine.on('recorded', async ({ L, R }) => {
    const k = S.recTarget;
    const discard = S.mode === 'discard';
    exitRec();
    if (discard || !k || L.length < engine.sr * 0.05) { flash('---'); return; }
    // ograniči na raspoloživu memoriju
    const max = Math.floor(S.recLimit * engine.sr);
    if (L.length > max) { L = L.subarray(0, max); R = R.subarray(0, max); }
    await importAudio(k, L, R, 'Sample');
  });

  async function importAudio(k, L, R, name) {
    const card = isCardBank(k[0]);
    const q = S.rec.quality, stereo = S.rec.stereo && !!R;
    const sr = engine.sr;
    let free = Math.max(0, capacitySec(card) - usedSec(card) + (S.samples[k] ? RK.Quality.cost(S.samples[k].L.length, sr, S.samples[k].meta.quality, !!S.samples[k].R) : 0));
    const maxLen = Math.floor(free * RK.Quality.FACTOR[q] / (stereo ? 2 : 1) * sr);
    if (maxLen < sr * 0.05) { flash('FUL', 1200); return false; }
    if (L.length > maxLen) { L = L.subarray(0, maxLen); if (R) R = R.subarray(0, maxLen); flash('FUL', 900); }
    const out = RK.Quality.apply(L, R, q, stereo, sr);
    const smp = { meta: { quality: q, sr, name: name || 'Sample', created: Date.now() }, L: out.L, R: out.R };
    const c = cfgOf(k);
    c.markStart = c.markEnd = null; c.markOn = false;
    c.bpm = guessBpm(out.L.length, sr);
    await storeSample(k, smp);
    saveSettings();
    return true;
  }

  // ---------------- tipke ----------------
  function cancel() {
    if (S.mode === 'recording') { S.mode = 'discard'; engine.recStop(); return; }
    if (S.mode === 'recStandby' || S.mode === 'recArmed') { exitRec(); return; }
    if (S.mode !== 'normal') { S.mode = 'normal'; S.markTmp = null; S.delTarget = null; return; }
    // u normalnom načinu CANCEL zaustavlja sve padove
    engine.stopAll(); S.playing.clear();
  }

  async function delButton() {
    if (S.mode === 'normal') {
      const any = [0, 1, 2, 3, 4, 5, 6, 7].some((p) => S.samples[key(p)]);
      if (!any) { flash('---'); return; }
      S.mode = 'del';
    } else if (S.mode === 'del') {
      S.mode = 'normal';
    } else if (S.mode === 'delSel') {
      const k = S.delTarget;
      S.mode = 'normal'; S.delTarget = null;
      if (k) { engine.stop(k); await removeSample(k); flash('dEL', 600); }
    }
  }

  function markButton() {
    const k = key(S.cur);
    const s = S.samples[k];
    if (!s) { flash('---'); return; }
    const c = cfgOf(k);
    if (S.mode === 'mark') {
      // druga točka = END
      const playingNow = S.playing.has(k);
      let a = S.markTmp, b = playingNow && S.pos[k] != null ? Math.round(S.pos[k]) : (c.reverse ? 0 : s.L.length);
      if (a > b) [a, b] = [b, a];
      if (b - a < engine.sr * 0.02) { flash('Err'); S.mode = 'normal'; return; }
      c.markStart = a; c.markEnd = b; c.markOn = true;
      S.mode = 'normal'; S.markTmp = null;
      saveSettings();
      return;
    }
    if (S.mode !== 'normal') return;
    if (S.playing.has(k) && S.pos[k] != null) {
      // prva točka = START (dok pad svira)
      S.markTmp = Math.round(S.pos[k]);
      S.mode = 'mark';
    } else if (c.markStart != null) {
      c.markOn = !c.markOn; // uključi/isključi označeni dio
      saveSettings();
    } else flash('---');
  }

  function bankButton(which) {
    if (S.mode !== 'normal' && S.mode !== 'recStandby') return;
    if (which === 'int') {
      if (!isCardBank(S.bank)) S.bank = S.bank === 'A' ? 'B' : 'A';
      else S.bank = S.lastInt;
      S.lastInt = S.bank;
    } else {
      if (!S.card.inserted) { flash('no', 1000); openCard(); return; }
      if (isCardBank(S.bank)) S.bank = S.bank === 'C' ? 'D' : 'C';
      else S.bank = S.lastCard;
      S.lastCard = S.bank;
    }
    if (S.mode === 'recStandby' && remainSec() < 0.1) flash('FUL');
    saveSettings();
  }

  function fxButton(type) {
    if (S.mode === 'recording') return;
    S.fx = S.fx === type ? null : type;
    engine.setFx(S.fx);
    engine.setCtl(S.ctl);
  }

  function modeButton(m) {
    const k = key(S.cur);
    const c = cfgOf(k);
    if (m === 'quality') {
      const i = RK.Quality.MODES.indexOf(S.rec.quality);
      S.rec.quality = RK.Quality.MODES[(i + 1) % 4];
      S.indOverrideUntil = performance.now() + 1500;
    } else if (m === 'stereo') {
      S.rec.stereo = !S.rec.stereo;
      S.indOverrideUntil = performance.now() + 1500;
    } else if (m === 'gate') {
      c.gate = !c.gate;
      if (!c.gate) { const pl = S.playing.get(k); if (pl) pl.latched = true; }
    } else if (m === 'loop') {
      c.loop = !c.loop;
      if (S.playing.has(k)) engine.send({ t: 'update', pad: k, loop: c.loop });
    } else if (m === 'reverse') {
      c.reverse = !c.reverse;
    }
    saveSettings();
  }

  function holdButton() {
    S.hold = !S.hold;
    if (S.hold) {
      for (const pl of S.playing.values()) pl.latched = true;
    } else {
      // otpuštanje: zaustavi gate padove koji se više ne drže
      for (const [k, pl] of [...S.playing]) {
        const c = cfgOf(k);
        if (c.gate && !pl.down) stopKey(k);
        else pl.latched = false;
      }
    }
  }

  async function sourceButton() {
    if (!S.source) {
      if (!(await ensureInput())) return;
      S.source = true;
    } else S.source = false;
    engine.setSource(S.source);
  }

  function tap() {
    const t = performance.now();
    S.taps = S.taps.filter((x) => t - x < 2500);
    S.taps.push(t);
    beatPhase = 0;
    if (S.taps.length >= 2) {
      const iv = [];
      for (let i = 1; i < S.taps.length; i++) iv.push(S.taps[i] - S.taps[i - 1]);
      const avg = iv.slice(-4).reduce((a, b) => a + b, 0) / Math.min(4, iv.length);
      setCurBpm(60000 / avg);
    }
  }

  // ---------------- događaji iz audio jezgre ----------------
  engine.on('ended', (k) => { S.playing.delete(k); delete S.pos[k]; });
  let peakUntil = 0;
  engine.on('status', (m) => {
    for (const [k, p] of m.pos) S.pos[k] = p;
    const lim = S.source || S.mode.startsWith('rec') || S.monitor ? 0.98 : 2;
    if (m.peak >= lim) peakUntil = performance.now() + 200;
    $('#peakLed').classList.toggle('on', S.power && performance.now() < peakUntil);
  });

  // ---------------- MIDI ----------------
  function onMidi(note, on) {
    const p = note - S.midiBase;
    if (p < 0 || p > 7) return;
    if (on) padDown(p); else padUp(p);
  }

  // ---------------- dijalozi ----------------
  const dlg = $('#dlg'), dlgBody = $('#dlgBody');
  function openDlg(html) { dlgBody.innerHTML = html; dlg.classList.remove('hidden'); }
  function closeDlg() { dlg.classList.add('hidden'); }
  $('#dlgClose').onclick = closeDlg;
  dlg.addEventListener('pointerdown', (e) => { if (e.target === dlg) closeDlg(); });

  async function openSettings() {
    const devs = S.power ? await engine.listInputs() : [];
    const opts = ['<option value="">Zadani ulaz (MIC)</option>']
      .concat(devs.filter((d) => d.deviceId && d.deviceId !== 'default').map((d) => `<option value="${d.deviceId}" ${d.deviceId === S.inputDevice ? 'selected' : ''}>${escapeHtml(d.label || 'Ulaz ' + d.deviceId.slice(0, 6))}</option>`));
    openDlg(`
      <h2>Postavke</h2>
      ${S.power ? '' : '<p>Uključi uređaj (POWER) da bi se prikazali ulazni uređaji.</p>'}
      <label>Ulaz (LINE IN / MIC)</label>
      <select id="setInput">${opts.join('')}</select>
      <label><input type="checkbox" id="setMonitor" ${S.monitor ? 'checked' : ''}> Stalno slušaj ulaz (monitoring) — pazi na mikrofonsku povratnu vezu</label>
      <label>MIDI IN — nota za PAD 1 (padovi 1–8 = ${noteName(S.midiBase)}…${noteName(S.midiBase + 7)})</label>
      <input type="number" id="setMidi" min="0" max="120" value="${S.midiBase}">
      <p style="color:#888;font-size:12px">MIDI ulazi: ${(S.midiNames && S.midiNames.length) ? escapeHtml(S.midiNames.join(', ')) : 'nijedan nije pronađen'}${S.inputLabel ? '<br>Aktivni audio ulaz: ' + escapeHtml(S.inputLabel) : ''}</p>
      <div class="row"><button id="setHelp">Upute</button><button id="setReset">Tvornički reset…</button></div>
    `);
    $('#setInput').onchange = async (e) => {
      S.inputDevice = e.target.value; saveSettings();
      if (S.inputOpen) { S.inputOpen = false; await ensureInput(); }
    };
    $('#setMonitor').onchange = (e) => { S.monitor = e.target.checked; engine.setMonitor(S.monitor || S.mode.startsWith('rec')); if (S.monitor) ensureInput(); saveSettings(); };
    $('#setMidi').onchange = (e) => { S.midiBase = Math.max(0, Math.min(120, +e.target.value || 60)); saveSettings(); };
    $('#setHelp').onclick = openHelp;
    $('#setReset').onclick = async () => {
      if (!confirm('Obrisati SVE semplove (interne i na kartici) i postavke?')) return;
      for (const k of Object.keys(S.samples)) await removeSample(k);
      S.cfg = {}; saveSettings(); closeDlg(); flash('CLr', 1200);
    };
  }

  function openCard() {
    const used = usedSec(true), cap = capacitySec(true);
    openDlg(`
      <h2>Memorijska kartica</h2>
      <p>${S.card.inserted
        ? `Kartica je umetnuta: <b>${S.card.capacityMB} MB</b> (≈ ${Math.round(cap)} s HI-FI mono). Zauzeto ≈ ${Math.round(used)} s, slobodno ≈ ${Math.round(Math.max(0, cap - used))} s.<br>Banke C i D su na kartici.`
        : 'Kartica nije umetnuta — banke C i D nisu dostupne.'}</p>
      ${S.card.inserted ? '' : `<label>Kapacitet nove kartice</label><select id="cardSize">${CARD_SIZES.map((m) => `<option ${m === 64 ? 'selected' : ''}>${m}</option>`).join('')}</select>`}
      <div class="row">
        ${S.card.inserted ? '<button id="cardSave">Spremi karticu u datoteku…</button><button id="cardEject">Izvadi karticu</button>' : '<button id="cardNew">Umetni novu (formatiranu) karticu</button>'}
        <button id="cardLoad">Učitaj karticu iz datoteke…</button>
      </div>
    `);
    const n = $('#cardNew');
    if (n) n.onclick = () => { S.card = { inserted: true, capacityMB: +$('#cardSize').value }; saveSettings(); closeDlg(); flash('Crd'); };
    const sv = $('#cardSave');
    if (sv) sv.onclick = async () => {
      const samples = {}, banksMeta = {};
      for (const [k, s] of Object.entries(S.samples)) if (isCardBank(k[0])) { samples[k] = s; }
      for (const [k, c] of Object.entries(S.cfg)) if (isCardBank(k[0])) banksMeta[k] = c;
      const blob = await RK.Files.encodeCard({ capacityMB: S.card.capacityMB, samples, banksMeta });
      RK.Files.download(blob, 'rk717-kartica.rkcard');
    };
    const ej = $('#cardEject');
    if (ej) ej.onclick = async () => {
      if (!confirm('Izvaditi karticu? Semplovi s banaka C i D bit će uklonjeni iz programa (spremi ih prije u datoteku).')) return;
      await ejectCard();
      closeDlg();
    };
    $('#cardLoad').onclick = async () => {
      const f = await RK.Files.pickFile('.rkcard');
      if (!f) return;
      try {
        const card = await RK.Files.decodeCard(f);
        await ejectCard();
        S.card = { inserted: true, capacityMB: card.capacityMB || 64 };
        for (const [k, s] of Object.entries(card.samples)) await storeSample(k, s);
        // postavke padova s kartice
        const meta = await readCardMeta(f);
        for (const [k, c] of Object.entries(meta)) S.cfg[k] = c;
        saveSettings(); closeDlg(); flash('Crd');
      } catch (e) { alert('Greška pri učitavanju kartice: ' + e.message); }
    };
  }

  async function readCardMeta(file) {
    const ab = await file.arrayBuffer();
    const jlen = new DataView(ab).getUint32(8, true);
    const index = JSON.parse(new TextDecoder().decode(new Uint8Array(ab, 12, jlen)));
    return index.banks || {};
  }

  async function ejectCard() {
    for (const k of Object.keys(S.samples)) if (isCardBank(k[0])) { engine.stop(k); await removeSample(k); }
    for (const k of Object.keys(S.cfg)) if (isCardBank(k[0])) delete S.cfg[k];
    S.card.inserted = false;
    if (isCardBank(S.bank)) S.bank = S.lastInt;
    saveSettings();
  }

  function openHelp() {
    openDlg(`
      <h2>RK-717 — kratke upute</h2>
      <h3>Sempliranje</h3>
      <p><b>REC</b> → prazni padovi trepću → odaberi pad → <b>REC</b> (start) → <b>REC</b> (stop).
      Prije starta odaberi kvalitetu (1. tipka ispod zaslona: HI-FI / STANDARD / LO-FI 1 / LO-FI 2) i MONO/STEREO (2. tipka).
      U REC načinu <b>CONTROL</b> = <b>REC LEVEL</b>, a <b>PEAK</b> lampica svijetli kod prebuđenja. Zaslon pokazuje preostale sekunde.
      Ako je uključen <b>SOURCE</b>, snima se cijeli izlaz (padovi + ulaz + efekt) — resampling.</p>
      <h3>Reprodukcija</h3>
      <p>3. tipka: TRIGGER/GATE · 4. tipka: LOOP/ONE SHOT · 5. tipka: NORMAL/REVERSE — vrijedi za trenutni pad.
      <b>HOLD</b> zadržava padove koji sviraju u GATE načinu. <b>CANCEL</b> izlazi iz bilo kojeg načina; u normalnom načinu zaustavlja sve padove.</p>
      <h3>Start / End point</h3>
      <p>Dok pad svira pritisni <b>MARK</b> (početak), pa opet <b>MARK</b> (kraj). MARK svijetli kad je označeni dio aktivan; kad pad ne svira, MARK ga uključuje/isključuje.</p>
      <h3>Brisanje</h3><p><b>DEL</b> → puni padovi trepću → odaberi pad → <b>DEL</b> potvrđuje. CANCEL odustaje.</p>
      <h3>REMAIN / CURRENT PAD</h3><p>Drži <b>REMAIN</b>: zaslon pokazuje preostale sekunde. Drži REMAIN i pritisni pad = odabir trenutnog pada bez zvuka.</p>
      <h3>Efekti</h3>
      <table>
      <tr><td><b>PITCH</b></td><td>promjena visine tona ±12 polutonova bez promjene tempa</td></tr>
      <tr><td><b>TIME</b></td><td>time-stretch: tempo 0.5×–2× bez promjene visine; zaslon pokazuje novi BPM</td></tr>
      <tr><td><b>DELAY</b></td><td>jeka, CONTROL = vrijeme kašnjenja (20 ms – 1.5 s)</td></tr>
      <tr><td><b>FILTER 1</b></td><td>rezonantni niskopropusni filtar, CONTROL = cutoff</td></tr>
      <tr><td><b>FILTER 2</b></td><td>rezonantni pojasnopropusni filtar, CONTROL = frekvencija</td></tr>
      <tr><td><b>RING MOD</b></td><td>prstenasti modulator, CONTROL = frekvencija</td></tr>
      </table>
      <p><b>SOURCE</b> primjenjuje efekt i na vanjski ulaz (MIC / LINE IN).</p>
      <h3>BPM</h3><p><b>TAP</b> — lupkaj u ritmu; ▲/▼ fino podešavanje. BPM se automatski procjenjuje nakon sempliranja.</p>
      <h3>Banke</h3><p><b>A/B</b> interna memorija, <b>C/D</b> memorijska kartica (klik na MEMORY CARD).</p>
      <h3>Tipkovnica</h3>
      <table>
      <tr><td><kbd>1</kbd>–<kbd>8</kbd></td><td>padovi</td></tr>
      <tr><td><kbd>H</kbd> HOLD · <kbd>S</kbd> SOURCE · <kbd>T</kbd> TAP · <kbd>↑</kbd>/<kbd>↓</kbd> BPM</td><td></td></tr>
      <tr><td><kbd>R</kbd> REC · <kbd>M</kbd> MARK · <kbd>Del</kbd> DEL · <kbd>Esc</kbd> CANCEL</td><td></td></tr>
      <tr><td><kbd>F1</kbd>–<kbd>F6</kbd></td><td>PITCH, TIME, DELAY, FILTER 1, FILTER 2, RING MOD</td></tr>
      <tr><td><kbd>Tab</kbd></td><td>A/B · <kbd>Shift</kbd>+<kbd>Tab</kbd> C/D</td></tr>
      </table>
      <h3>Datoteke</h3><p>Desni klik na pad: učitaj WAV/MP3/… ili izvezi WAV. Datoteke se mogu i povući mišem na pad.</p>
    `);
  }

  function noteName(n) { return ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'][n % 12] + (Math.floor(n / 12) - 1); }
  function escapeHtml(s) { return String(s).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c])); }

  // ---------------- kontekstni izbornik pada ----------------
  const ctx = $('#ctxMenu');
  function openCtx(p, x, y) {
    const k = key(p);
    const has = !!S.samples[k];
    ctx.innerHTML = `<div class="ctx-title">Banka ${S.bank} · Pad ${p + 1}</div>
      <button data-a="load">Učitaj audio datoteku…</button>
      ${has ? '<button data-a="export">Izvezi WAV…</button><button data-a="del">Obriši</button>' : ''}`;
    ctx.style.left = Math.min(x, innerWidth - 200) + 'px';
    ctx.style.top = Math.min(y, innerHeight - 120) + 'px';
    ctx.classList.remove('hidden');
    ctx.onclick = async (e) => {
      const a = e.target.dataset.a;
      ctx.classList.add('hidden');
      if (a === 'load') {
        const f = await RK.Files.pickFile('audio/*,.wav,.mp3,.aif,.aiff,.flac,.ogg');
        if (f) loadFileToPad(p, f);
      } else if (a === 'export') {
        const s = S.samples[k];
        RK.Files.download(RK.Files.encodeWav(s.L, s.R, s.meta.sr), `RK717_${k}.wav`);
      } else if (a === 'del') {
        if (confirm(`Obrisati pad ${p + 1} u banci ${S.bank}?`)) { engine.stop(k); await removeSample(k); }
      }
    };
  }
  document.addEventListener('pointerdown', (e) => { if (!ctx.contains(e.target)) ctx.classList.add('hidden'); }, true);

  async function loadFileToPad(p, file) {
    if (!S.power) await powerOn();
    if (!S.power) return;
    const k = key(p);
    if (S.samples[k] && !confirm(`Pad ${p + 1} (banka ${S.bank}) već ima sempl. Zamijeniti?`)) return;
    try {
      flash('Lod', 5000);
      const { L, R } = await engine.decodeFile(file);
      engine.stop(k);
      const ok = await importAudio(k, L, R, file.name);
      if (ok) { S.cur = p; flash('Lod', 400); }
    } catch (e) { flash('Err', 1200); console.error(e); }
  }

  // ---------------- povezivanje kontrola ----------------
  function bindPress(el, down, up) {
    el.addEventListener('pointerdown', (e) => {
      if (e.button !== 0) return;
      e.preventDefault();
      el.setPointerCapture?.(e.pointerId);
      el.classList.add('down');
      down(e);
    });
    const u = (e) => { if (!el.classList.contains('down')) return; el.classList.remove('down'); if (up) up(e); };
    el.addEventListener('pointerup', u);
    el.addEventListener('pointercancel', u);
  }

  function needPower(fn) {
    return (...a) => { if (!S.power) { powerOn(); return; } fn(...a); };
  }

  $$('.pad').forEach((el) => {
    const p = +el.dataset.pad;
    bindPress(el, () => padDown(p), () => padUp(p));
    el.addEventListener('contextmenu', (e) => { e.preventDefault(); openCtx(p, e.clientX, e.clientY); });
    el.addEventListener('dragover', (e) => { e.preventDefault(); el.classList.add('dragover'); });
    el.addEventListener('dragleave', () => el.classList.remove('dragover'));
    el.addEventListener('drop', (e) => {
      e.preventDefault(); el.classList.remove('dragover');
      const f = e.dataTransfer.files[0];
      if (f) loadFileToPad(p, f);
    });
  });
  document.addEventListener('dragover', (e) => e.preventDefault());
  document.addEventListener('drop', (e) => e.preventDefault());

  $$('.fx').forEach((el) => bindPress(el, needPower(() => fxButton(el.dataset.fx))));
  $$('[data-mode]').forEach((el) => bindPress(el, needPower(() => modeButton(el.dataset.mode))));
  bindPress($('#btnRec'), () => recButton());
  bindPress($('#btnDel'), needPower(delButton));
  bindPress($('#btnMark'), needPower(markButton));
  bindPress($('#btnCancel'), needPower(cancel));
  bindPress($('#btnRemain'), needPower(() => { S.remainHeld = true; }), () => { S.remainHeld = false; });
  bindPress($('#btnAB'), needPower(() => bankButton('int')));
  bindPress($('#btnCD'), needPower(() => bankButton('card')));
  bindPress($('#btnHold'), needPower(holdButton));
  bindPress($('#btnSource'), needPower(sourceButton));
  bindPress($('#btnTap'), needPower(tap));

  // strelice BPM s ponavljanjem kad se drže
  let arrowTimer = null;
  bindPress($('#btnArrows'), needPower((e) => {
    const r = $('#btnArrows').getBoundingClientRect();
    const dir = e.clientX < r.left + r.width / 2 ? -1 : 1;
    const step = () => setCurBpm(curBpm() + dir * (e.shiftKey ? 0.1 : 1));
    step();
    let delay = 400;
    const rep = () => { step(); delay = Math.max(40, delay * 0.8); arrowTimer = setTimeout(rep, delay); };
    arrowTimer = setTimeout(rep, delay);
  }), () => clearTimeout(arrowTimer));

  $('#powerSwitch').addEventListener('click', (e) => { e.stopPropagation(); if (S.power) powerOff(); else powerOn(); });
  $$('[data-open="settings"]').forEach((el) => el.addEventListener('click', openSettings));
  $$('[data-open="card"]').forEach((el) => el.addEventListener('click', openCard));

  const volKnob = new RK.Knob($('#knobVolume'), S.volume, (v) => {
    S.volume = v; engine.setVolume(v * v * 1.4); saveSettings();
  });
  $('#knobControl').dataset.center = '1';
  const ctlKnob = new RK.Knob($('#knobControl'), S.ctl, (v) => {
    S.ctl = v;
    engine.setCtl(v);
    if (S.mode.startsWith('rec')) applyInGain();
    else if (S.source || S.monitor) applyInGain();
    S.ctlShowUntil = performance.now() + 1000;
    saveSettings();
  });

  // klik bilo gdje na uređaju kad je ugašen = uključi
  face.addEventListener('pointerdown', () => { if (!S.power) powerOn(); });

  // ---------------- tipkovnica ----------------
  const keyDown = new Set();
  document.addEventListener('keydown', (e) => {
    if (e.target.closest && e.target.closest('input,select,textarea')) return;
    if (!dlg.classList.contains('hidden')) { if (e.key === 'Escape') closeDlg(); return; }
    const c = e.code;
    if (keyDown.has(c)) { if (c === 'ArrowUp' || c === 'ArrowDown') e.preventDefault(); else return; }
    keyDown.add(c);
    const m = c.match(/^(Digit|Numpad)([1-8])$/);
    if (m) { padDown(+m[2] - 1); flashPad(+m[2] - 1, true); return; }
    if (!S.power) { if (c === 'Space' || c === 'Enter') powerOn(); return; }
    const fxKeys = { F1: 'pitch', F2: 'time', F3: 'delay', F4: 'filter1', F5: 'filter2', F6: 'ringmod' };
    if (fxKeys[e.key]) { e.preventDefault(); fxButton(fxKeys[e.key]); return; }
    switch (e.key.toLowerCase()) {
      case 'h': holdButton(); break;
      case 's': sourceButton(); break;
      case 't': tap(); break;
      case 'r': recButton(); break;
      case 'm': markButton(); break;
      case 'delete': case 'backspace': delButton(); break;
      case 'escape': cancel(); break;
      case 'arrowup': e.preventDefault(); setCurBpm(curBpm() + (e.shiftKey ? 0.1 : 1)); break;
      case 'arrowdown': e.preventDefault(); setCurBpm(curBpm() - (e.shiftKey ? 0.1 : 1)); break;
      case 'tab': e.preventDefault(); bankButton(e.shiftKey ? 'card' : 'int'); break;
      case '?': openHelp(); break;
      case 'q': S.remainHeld = true; break;
    }
  });
  document.addEventListener('keyup', (e) => {
    keyDown.delete(e.code);
    const m = e.code.match(/^(Digit|Numpad)([1-8])$/);
    if (m) { padUp(+m[2] - 1); flashPad(+m[2] - 1, false); }
    if (e.key.toLowerCase() === 'q') S.remainHeld = false;
  });
  function flashPad(p, down) { $(`.pad[data-pad="${p}"]`).classList.toggle('down', down); }

  // ---------------- skaliranje uređaja na prozor ----------------
  function fit() {
    const w = innerWidth, h = innerHeight - 24;
    const s = Math.min(w / 560, h / 760);
    $('#stage').style.transform = `scale(${Math.max(0.4, s)})`;
  }
  addEventListener('resize', fit);
  fit();

  // ---------------- start ----------------
  loadAll().then(() => {
    volKnob.set(S.volume, false);
    ctlKnob.set(S.ctl, false);
    if (S.bank && isCardBank(S.bank) && !S.card.inserted) S.bank = 'A';
    render();
    requestAnimationFrame(frame);
  });

  window.RK.app = { S, engine, powerOn, padDown, padUp, recButton, importAudio };
})();
